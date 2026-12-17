// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <Mib/Core/Core>
#include <Mib/Core/DynamicLibrary>
#include <Mib/Concurrency/OSMainRunLoop>

#include <glib.h>
#include <math.h>

namespace NMib::NConcurrency::NPrivate
{
	namespace
	{
		// GLib is loaded at run time so that only programs with an OS main run loop need it
		struct CGLibLibrary : public CDynamicLibraryUtility
		{
			constexpr CGLibLibrary();

			decltype(&::g_main_context_default) m_fMainContextDefault = nullptr;
			decltype(&::g_main_context_acquire) m_fMainContextAcquire = nullptr;
			decltype(&::g_main_context_iteration) m_fMainContextIteration = nullptr;
			decltype(&::g_main_context_wakeup) m_fMainContextWakeup = nullptr;
			decltype(&::g_idle_source_new) m_fIdleSourceNew = nullptr;
			decltype(&::g_timeout_source_new) m_fTimeoutSourceNew = nullptr;
			decltype(&::g_source_set_callback) m_fSourceSetCallback = nullptr;
			decltype(&::g_source_set_priority) m_fSourceSetPriority = nullptr;
			decltype(&::g_source_attach) m_fSourceAttach = nullptr;
			decltype(&::g_source_destroy) m_fSourceDestroy = nullptr;
			decltype(&::g_source_unref) m_fSourceUnref = nullptr;

		protected:
			void fp_ClearSymbols() override;
			void fp_FetchSymbols() override;
		};

		constexpr CGLibLibrary::CGLibLibrary()
			: CDynamicLibraryUtility(NStr::gc_Str<"libglib-2.0.so.0">, EDLFlag_NoThrow)
		{
		}

		void CGLibLibrary::fp_ClearSymbols()
		{
			m_fMainContextDefault = nullptr;
			m_fMainContextAcquire = nullptr;
			m_fMainContextIteration = nullptr;
			m_fMainContextWakeup = nullptr;
			m_fIdleSourceNew = nullptr;
			m_fTimeoutSourceNew = nullptr;
			m_fSourceSetCallback = nullptr;
			m_fSourceSetPriority = nullptr;
			m_fSourceAttach = nullptr;
			m_fSourceDestroy = nullptr;
			m_fSourceUnref = nullptr;
		}

		void CGLibLibrary::fp_FetchSymbols()
		{
			fp_Fetch(m_fMainContextDefault, "g_main_context_default");
			fp_Fetch(m_fMainContextAcquire, "g_main_context_acquire");
			fp_Fetch(m_fMainContextIteration, "g_main_context_iteration");
			fp_Fetch(m_fMainContextWakeup, "g_main_context_wakeup");
			fp_Fetch(m_fIdleSourceNew, "g_idle_source_new");
			fp_Fetch(m_fTimeoutSourceNew, "g_timeout_source_new");
			fp_Fetch(m_fSourceSetCallback, "g_source_set_callback");
			fp_Fetch(m_fSourceSetPriority, "g_source_set_priority");
			fp_Fetch(m_fSourceAttach, "g_source_attach");
			fp_Fetch(m_fSourceDestroy, "g_source_destroy");
			fp_Fetch(m_fSourceUnref, "g_source_unref");
		}

		CGLibLibrary &fg_GLib()
		{
			static CGLibLibrary s_Library;
			static bool s_bLoaded = [&]
				{
					s_Library.f_Reload();
					return s_Library.f_OK();
				}
				()
			;

			if (!s_bLoaded)
				DMibError("GLib (libglib-2.0.so.0) is needed for the OS main run loop and could not be loaded");

			return s_Library;
		}

		// The default main context is one per process, so a wake is consumed by whichever wrapper waits next, as with the
		// native run loop of macOS
		constinit NAtomic::TCAtomic<bool> g_bPendingWake = false;

		// Only the thread that waits on the main run loop may dispatch it. It keeps the default context for good, so another
		// thread iterating that context cannot run main thread actors or the callback of a wait's timer
		constinit thread_local bool g_bOwnsContext = false;

		// Counts the dispatched functions that ran on this thread, so a wait that handled actor work, also in a nested loop or a
		// nested wait, does not report a timeout
		constinit thread_local uint64 g_nDispatchedWork = 0;

		gboolean fg_SetFlag(gpointer _pFlag)
		{
			*(bool *)_pFlag = true;
			return G_SOURCE_REMOVE;
		}
	}

	void fg_OSMainRunLoop_Initialize()
	{
		fg_GLib();
	}

	void fg_OSMainRunLoop_Wake()
	{
		if (g_bPendingWake.f_Exchange(true))
			return;

		auto &GLib = fg_GLib();
		GLib.m_fMainContextWakeup(GLib.m_fMainContextDefault());
	}

	// A negative timeout waits indefinitely. Returns true when the timeout passed without a wake or handled actor work
	bool fg_OSMainRunLoop_Wait(fp64 _Timeout)
	{
		auto &GLib = fg_GLib();
		GMainContext *pContext = GLib.m_fMainContextDefault();
		// Another thread can hold the context for a moment, as g_main_context_invoke does while it runs a callback inline
		for (umint iAttempt = 0; !g_bOwnsContext && iAttempt < 1000; ++iAttempt)
		{
			g_bOwnsContext = GLib.m_fMainContextAcquire(pContext);
			if (!g_bOwnsContext)
				NSys::fg_Thread_Sleep(0.001f);
		}
		// Nothing else in the process may iterate the default context. A wait on another thread would block for good, also in
		// builds without checks, so it stops here instead
		if (!g_bOwnsContext)
			DMibPDebugBreak;

		if (g_bPendingWake.f_Exchange(false))
		{
			GLib.m_fMainContextIteration(pContext, false);
			return false;
		}

		if (_Timeout == 0.0)
		{
			bool bDispatched = GLib.m_fMainContextIteration(pContext, false);
			bool bWoken = g_bPendingWake.f_Exchange(false);
			return !bDispatched && !bWoken;
		}

		if (_Timeout < 0.0)
		{
			GLib.m_fMainContextIteration(pContext, true);
			g_bPendingWake = false;
			return false;
		}

		// Rounded up, so the wait never ends before the timeout
		double Milliseconds = ceil(_Timeout.f_Get() * 1000.0);
		if (Milliseconds < 1.0)
			Milliseconds = 1.0;
		else if (Milliseconds > 4294967295.0)
			Milliseconds = 4294967295.0;

		bool bTimerFired = false;
		uint64 nDispatchedBefore = g_nDispatchedWork;
		GSource *pTimer = GLib.m_fTimeoutSourceNew(guint(Milliseconds));
		// An iteration dispatches only the ready sources of the highest priority, so the timer never fires in an iteration
		// that also handles work of the default priority, which would be reported as a timeout
		GLib.m_fSourceSetPriority(pTimer, G_PRIORITY_DEFAULT + 1);
		GLib.m_fSourceSetCallback(pTimer, &fg_SetFlag, &bTimerFired, nullptr);
		GLib.m_fSourceAttach(pTimer, pContext);

		GLib.m_fMainContextIteration(pContext, true);

		GLib.m_fSourceDestroy(pTimer);
		GLib.m_fSourceUnref(pTimer);

		bool bWoken = g_bPendingWake.f_Exchange(false);
		return bTimerFired && !bWoken && g_nDispatchedWork == nDispatchedBefore;
	}

	// Work that a wrapper ran from its own queue, which counts for the waits that run further out
	void fg_OSMainRunLoop_RanWork()
	{
		++g_nDispatchedWork;
	}

	// Always runs the function from a later iteration of the main context, also when called on the thread that runs it
	void fg_OSMainRunLoop_Dispatch(NFunction::TCFunctionMovable<void ()> &&_fFunction)
	{
		auto &GLib = fg_GLib();
		auto *pFunction = new NFunction::TCFunctionMovable<void ()>(fg_Move(_fFunction));

		GSource *pSource = GLib.m_fIdleSourceNew();
		GLib.m_fSourceSetPriority(pSource, G_PRIORITY_DEFAULT);
		GLib.m_fSourceSetCallback
			(
				pSource
				, [](gpointer _pData) -> gboolean
				{
					(*(NFunction::TCFunctionMovable<void ()> *)_pData)();
					++g_nDispatchedWork;
					return G_SOURCE_REMOVE;
				}
				, pFunction
				, [](gpointer _pData)
				{
					delete (NFunction::TCFunctionMovable<void ()> *)_pData;
				}
			)
		;
		GLib.m_fSourceAttach(pSource, GLib.m_fMainContextDefault());
		GLib.m_fSourceUnref(pSource);
	}
}
