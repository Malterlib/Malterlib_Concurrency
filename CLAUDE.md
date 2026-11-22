# CLAUDE.md - Concurrency Module

This file provides guidance to Claude Code (claude.ai/code) when working with the Concurrency module in the Malterlib framework.

## Module Overview

The Concurrency module provides a comprehensive actor-based concurrency framework with async/await support, distributed computing capabilities, and safe concurrent programming patterns. Key features include:

- **Actor Model** - Sequential execution within actors, safe concurrent execution across actors
- **Coroutines** - C++20 coroutines with `TCFuture`/`TCPromise` for async/await patterns
- **Distributed Actors** - Transparent remote actor communication across processes and hosts
- **Distributed Applications** - Framework for building distributed systems with authentication and trust management
- **Thread Management** - Run loops, thread pools, and work queues
- **Async Utilities** - AsyncResult, AsyncGenerator, futures, and promises
- **Safe Destruction** - Automatic cleanup and lifetime management

## Architecture

### Core Components

#### Actor System
- **CActor** - Base class for all actors
- **TCActor** - Template wrapper providing type-safe actor references
- **CActorHolder** - Internal management of actor lifetime and execution
- **CConcurrencyManager** - Central coordinator for actor execution and thread pools
- **CRunLoop** - Event loop for actor message processing
- **CRunQueue** - Queue for pending actor messages

#### Async/Await System
- **TCFuture** - Awaitable future type for async operations
- **TCPromise** - Promise type for setting async results
- **TCAsyncResult** - Result type containing value or exception
- **Coroutines** - C++20 coroutine support with safety checks
- **TCAsyncGenerator** - Async generator for streaming results

#### Distributed System
- **TCDistributedActor** - Remote actor reference
- **CDistributedActorManager** - Manages remote actor connections
- **CDistributedApp** - Base class for distributed applications
- **CDistributedTrustManager** - Authentication and trust for distributed actors
- **CRuntimeTypeRegistry** - Runtime type information for remote calls

### Design Principles

1. **Safe Concurrency** - Actors execute sequentially, preventing data races
2. **Always Get Result** - RAII ensures all async operations return a result or exception
3. **Safe Destruction** - Automatic cleanup when actors go out of scope
4. **Minimize Boilerplate** - Operator overloading and coroutines reduce code complexity
5. **Transparent Distribution** - Same API for local and remote actor calls
6. **Linear Scaling** - Lock-free operations and thread pool per core
7. **Low Overhead** - 100-300 cycles per actor call with saturated queue

## File Organization

```
Concurrency/
├── Include/Mib/Concurrency/       # Public headers
│   ├── Actor/                     # Actor-specific utilities
│   ├── *Actor*                    # Actor system headers
│   ├── Async*                     # Async utilities
│   ├── Coroutine                  # Coroutine support
│   ├── Distributed*               # Distributed computing
│   ├── RunLoop/RunQueue           # Execution infrastructure
│   └── ConcurrencyManager         # Central manager
├── Source/                        # Implementation files
│   ├── Actor/                     # Actor implementation
│   ├── DistributedActor/          # Distributed actor implementation
│   ├── DistributedApp/            # Distributed app framework
│   ├── DistributedTrust/          # Trust management
│   └── DistributedDDPBridge/      # DDP bridge implementation
├── Test/                          # Unit tests
├── Apps/                          # Example applications
└── Documentation/                 # Design documentation
```

## Usage Examples

### Basic Actor

```cpp
#include <Mib/Concurrency/ConcurrencyManager>

// Define an actor class
class CMyActor : public CActor
{
public:
	// Async function returning future
	TCFuture<int32> f_Calculate(int32 _Value)
	{
		// Perform async work
		co_await f_DoAsyncWork();

		// Access member data safely (single-threaded within actor)
		m_Counter += _Value;

		co_return m_Counter;
	}

	TCFuture<void> f_DoAsyncWork()
	{
		// Simulate async operation
		co_await fg_Timeout(0.1);
		co_return {};
	}

private:
	int32 m_Counter = 0;
};

// Using the actor
TCFuture<void> f_UseActor()
{
	// Create actor instance
	TCActor<CMyActor> MyActor = fg_Construct<CMyActor>();

	// Call actor method (returns future)
	int32 Result = co_await MyActor(&CMyActor::f_Calculate, 5);

	DConOut("Result: {}\n", Result);

	co_return {};
}
```

### Actor with Callbacks

```cpp
class CEventActor : public CActor
{
public:
	// Register callback with subscription for lifetime management
	TCFuture<CActorSubscription> f_Subscribe(TCActorFunctor<void(int32)> _fCallback)
	{
		auto *pCallback = &m_Callbacks.f_Insert(fg_Move(_fCallback));

		// Return subscription to track lifetime
		co_return g_ActorSubscription / [this, pCallback]
			{
				m_Callbacks.f_Remove(pCallback);
			}
		;
	}

	TCFuture<void> f_TriggerEvent(int32 _Value)
	{
		for (auto &fCallback : m_Callbacks)
		{
			co_await fCallback(_Value);
		}
		co_return {};
	}

private:
	TCLinkedList<TCActorFunctor<void(int32)>> m_Callbacks;
};

// Using subscriptions
TCFuture<void> f_UseSubscription()
{
	TCActor<CEventActor> EventActor = fg_Construct<CEventActor>();

	// Subscribe with automatic cleanup
	CActorSubscription Subscription = co_await EventActor
		(
			&CEventActor::f_Subscribe
			, g_ActorFunctor / [](int32 _Value) -> TCFuture<void>
			{
				DConOut("Event: {}\n", _Value);
				co_return {};
			}
		)
	;

	// Trigger events
	co_await EventActor(&CEventActor::f_TriggerEvent, 42);

	// Subscription automatically cleaned up when it goes out of scope
	co_return {};
}
```

### Error Handling

```cpp
class CErrorActor : public CActor
{
public:
	TCFuture<int32> f_MayFail(bool _bShouldFail)
	{
		if (_bShouldFail)
			co_return DMibErrorInstance("Operation failed");

		co_return 42;
	}
};

TCFuture<void> f_HandleErrors()
{
	TCActor<CErrorActor> Actor = fg_Construct<CErrorActor>();

	// Method 1: Using TCAsyncResult
	TCAsyncResult<int32> Result = co_await Actor(&CErrorActor::f_MayFail, true).f_Wrap();

	if (!Result)
	{
		DConErrOut("Error: {}\n", Result.f_GetExceptionStr());
		co_return {};
	}

	DConOut("Success: {}\n", *Result);

	// Method 2: Let exception propagate, the TCFuture of this function will be resolved with the error
	int32 Value = co_await Actor(&CErrorActor::f_MayFail, true);
	DConOut("Value: {}\n", Value);

	co_return {};
}
```

### Distributed TLS strength

Distribution-manager listen and connection settings default
`m_MinimumCryptoStrength` to
`NCryptography::ECryptoStrength::mc_EquivalentSymmetric256bit`.
The same setting is available in trust-manager options and through
`CDistributedAppActor_Settings::f_MinimumCryptoStrength`. It is applied when TLS
contexts are created; updating connection settings affects the next reconnect.

Tests that deliberately use P-256 credentials set
`mc_EquivalentSymmetric128bit` explicitly. Ordinary `CSSLContext` users retain
the compatible policy unless they opt into a minimum; see Network/CLAUDE.md for
its algorithm checks and TLS protocol limits.

### Exception stream versions

Exceptions sent between actors stream with a version of their own: `mc_StreamVersion` on the exception's specific data,
0 by default, read with `_Stream.f_GetVersion()` in its `f_Stream`. A newer version can add fields at the end, and readers
skip what they don't know. Peers older than `EDistributedActorProtocolVersion_ExceptionStreamVersions` get version 0.
Data that extends an inherited stream sets the version that data expects before calling it, as
`CGitHostingProviderExceptionData` does.

A plain `CExceptionPointer` can't be streamed: `_Stream << pException` fails to compile with a `static_assert`, since only
the containing data knows whether its reader has exception stream versions. Instead:

- Stream an `NException::CStreamableExceptionPointer`. By default it streams the exception with its stream version, which
  needs every reader of the data to have exception stream versions.
- When the reader can be older, give the containing data an `mc_StreamVersion` and pass `bVersioned` as
  `_Stream.f_GetVersion() >= <version>`: to `CStreamableExceptionPointer(pException, bVersioned)`, or to
  `NConcurrency::NPrivate::fg_FeedException(_Stream, pException, bVersioned)` and `fg_ConsumeException(_Stream, bVersioned)`
  for a member that stays a `CExceptionPointer`, like `CExceptionWrappedData`. Both sides must pass the same `bVersioned`;
  the stream itself doesn't say which format it holds.

### Distributed Actors

```cpp
// Define distributed interface
class CMyServiceInterface : public CActor
{
public:
	static constexpr ch8 const *mc_pDefaultNamespace = "com.company/MyService";

	enum : uint32
	{
		EProtocolVersion_Min = 0x101,
		EProtocolVersion_Current = 0x101
	};

	CMyServiceInterface()
	{
		// Publish functions for remote access
		DPublishActorFunction(CMyServiceInterface::f_ProcessData);
	}

	virtual TCFuture<CStr> f_ProcessData(CStr _Input) = 0;
};

// Implement service
class CMyService : public CActor
{
public:
	// Delegated implementation
	struct CServiceImpl : public CMyServiceInterface
	{
		TCFuture<CStr> f_ProcessData(CStr _Input) override
		{
			co_return m_pThis->fp_ProcessInternal(_Input);
		}

		DDelegatedActorImplementation(CMyService);
	};

	TCFuture<void> f_Publish()
	{
		// Publish service for remote access
		co_await m_ServiceInterface.f_Publish<CMyServiceInterface>(fg_GetDistributionManager(), this, 10.0);

		co_return {};
	}

private:
	CStr fp_ProcessInternal(CStr const &_Input)
	{
		return "Processed: {}"_f << _Input;
	}

	TCDistributedActorInstance<CServiceImpl> m_ServiceInterface;
};

// Client subscribing to service
TCFuture<void> f_UseRemoteService()
{
	// Subscribe to remote services
	auto RemoteServices = co_await g_TrustManager->f_SubscribeTrustedActors<CMyServiceInterface>();

	co_await RemoteServices.f_OnActor(g_ActorFunctor / [](TCDistributedActor<CMyServiceInterface> _Service, CTrustedActorInfo _Info) -> TCFuture<void>
		{
			// Call remote service
			CStr Result = co_await _Service.f_CallActor(&CMyServiceInterface::f_ProcessData)("Hello");

			DConOut("Remote result: {}\n", Result);
			co_return {};
		}
		, g_ActorFunctor / [](TCWeakDistributedActor<CActor> _Actor, CTrustedActorInfo _Info) -> TCFuture<void>
		{
			DConOut("Service disconnected\n");
			co_return {};
		}
	);

	co_return {};
}
```

### Parallel Execution

```cpp
// Dispatch work to thread pool
TCFuture<void> f_ParallelWork()
{
	// Get blocking actor for I/O operations
	auto BlockingActorCheckout = fg_BlockingActor();

	// Dispatch blocking operation
	CStr FileContent = co_await
		(
			g_Dispatch(BlockingActorCheckout) / []() -> CStr
			{
				// This runs on thread pool, safe for blocking
				return CFile::fs_ReadStringFromFile("/path/to/file");
			}
		)
	;

	// Parallel foreach
	TCVector<int32> Data = {1, 2, 3, 4, 5};
	co_await fg_ParallelForEach
		(
			Data
			, [](int32 &_Value) -> TCFuture<void>
			{
				_Value *= 2;
				co_return {};
			}
		)
	;

	co_return {};
}
```

### Bounded Blocking Actors

Every `fg_BlockingActor()` checkout that is not free is a thread, so code that queues
many operations at once takes turns on a bounded set instead of checking one out per
operation. `CRoundRobinBlockingActors` serves one actor or coroutine;
`CSharedRoundRobinBlockingActors` serves callers on different threads.

```cpp
TCSharedPointer<CSharedRoundRobinBlockingActors> pBlockingActors = fg_Construct(umint(4));

CStr Content = co_await
	(
		g_Dispatch(pBlockingActors->f_Next()) / [Path]() -> CStr
		{
			return CFile::fs_ReadStringFromFile(Path);
		}
	)
;
```

### Actor Destruction

```cpp
class CCleanupActor : public CActor
{
protected:
	// Override for async cleanup
	TCFuture<void> fp_Destroy() override
	{
		DConOut("Cleaning up...\n");

		// Perform async cleanup
		co_await fp_SaveState();
		co_await fp_CloseConnections();

		co_return {};
	}

private:
	TCFuture<void> fp_SaveState()
	{
		// Save state before destruction
		co_return {};
	}

	TCFuture<void> fp_CloseConnections()
	{
		// Close network connections
		co_return {};
	}
};

TCFuture<void> f_ManualDestroy()
{
	TCActor<CCleanupActor> Actor = fg_Construct<CCleanupActor>();

	// Manual destruction
	auto Result = co_await fg_Move(Actor).f_Destroy().f_Wrap();
	if (!Result)
		DConErrOut("Destroy failed: {}\n", Result.f_GetExceptionStr());

	// Actor also destroyed automatically when TCActor goes out of scope
	co_return {};
}
```

## Common Patterns

### Actor Call Syntax

```cpp
// Basic call with result
int32 Value = co_await MyActor(&CMyActor::f_Function, Param1, Param2);

// Call with error handling
TCAsyncResult<int32> Result = co_await MyActor(&CMyActor::f_Function, Param).f_Wrap();
if (!Result)
{
	// Handle error
}

// Discard result
MyActor(&CMyActor::f_Function).f_DiscardResult();

// With timeout
int32 Value = co_await MyActor(&CMyActor::f_Function).f_Timeout(5.0, "Operation timed out");

// Direct callback (without coroutines)
MyActor(&CMyActor::f_Function) > [](TCAsyncResult<int32> _Result)
	{
		// Handle result
	}
;
```

### Promise/Future Patterns

```cpp
// Creating promise/future pair
TCPromise<int32> Promise;
TCFuture<int32> Future = Promise.f_GetFuture();

// Setting result
Promise.f_SetResult(42);
// or
Promise.f_SetException(DMibErrorInstance("Failed"));

// Promise with callback
MyActor(&CMyActor::f_Function) > Promise / [Promise](int32 _Value)
	{
		// Exception handling done automatically
		Promise.f_SetResult(_Value * 2);
	}
;
```

### Actor Functors

```cpp
// Create actor functor
auto Functor = g_ActorFunctor / [this](int32 _Value) -> TCFuture<void>
	{
		DConOut("Received: {}\n", _Value);
		co_return {};
	}
;

// With subscription for cleanup
auto Functor = g_ActorFunctor
	(
		g_ActorSubscription / [this]() -> TCFuture<void>
		{
			// Called when functor goes out of scope
			co_await fp_Cleanup();
			co_return {};
		}
	)
	/ [this](int32 _Value) -> TCFuture<void>
	{
		co_await fp_HandleValue(_Value);
		co_return {};
	}
;
```

### Resource Cleanup Helpers

```cpp
// Ensure an actor is destroyed even if the coroutine exits early
TCActor<CFileTransferSend> Upload = fg_ConstructActor<CFileTransferSend>(_Path);
auto DestroyUpload = co_await fg_AsyncDestroy(Upload);

// The caller's AsyncResult may go out of scope while cleanup is suspended.
auto DestroyResult = co_await fg_AsyncDestroy
	(
		[&]() -> TCFuture<void>
		{
			auto ToDestroy = fg_Move(AsyncResult);
			co_await fg_Move(ToDestroy).f_Destroy();
			co_return {};
		}
	)
;

// Re-validate pointers after suspension
TCFuture<void> f_Process(CStr _Key)
{
	CValue *pValue = nullptr;

	auto OnResume = co_await fg_OnResume
		(
			[&]() -> CExceptionPointer
			{
				pValue = mp_Items.f_FindEqual(_Key);
				if (!pValue)
					return DMibErrorInstance("Value disappeared");

				return {};
			}
		)
	;

	co_await pValue->f_DoWork();
	co_return {};
}
```

- Use the `fg_AsyncDestroy` helper instead of manual `g_OnScopeExit` plumbing when an actor/functor needs structured teardown.
- Store the result of `co_await fg_AsyncDestroy(...)` in a local variable. When the variable goes out of scope,
  its destructor starts cleanup and registers the resulting future with the coroutine. Discarding the result starts
  cleanup at the end of the statement. Keep the variable in the coroutine that awaited the helper and declare it
  after the objects it references.
- A cleanup coroutine can outlive the caller's local variables. Before cleanup first suspends, copy or move any
  values it will still need from those variables into its own locals. `co_await ECoroutineFlag_CaptureExceptions`
  does not suspend.
- These helpers schedule destruction on the owning actor.
- An actor destroys a dispatched function and its captures after the function's result has resumed the caller. When the
  captures must be gone before the coroutine returns, as a copy of something the caller destroys afterwards, use `auto
  Synchronize = co_await fg_SynchronizeOnExit(Actor);`, which waits for a call on the actor when the coroutine returns,
  so keep it in scope through the last dispatch it covers. Given a blocking actor checkout, it also releases the
  checkout only after that call. It covers what the coroutine dispatched and awaited, not a dispatched coroutine that
  moves on to another actor. Sham actors, as `fg_ThisConcurrentActor()`, pick a real actor for each call and direct call
  actors run calls on the caller's thread, so they are refused.
- Use `fg_OnResume` to check a condition that can change while a coroutine is suspended. For example, another actor
  call can erase an entry, so look up the entry again before using a pointer to it.
- `co_await fg_OnResume(...)` runs the check immediately. Keep the returned scope in a local variable to repeat the
  check whenever the coroutine resumes. Discarding the scope leaves only the initial check.
- The check runs synchronously and must never throw. The framework calls it from a `noexcept` function on resume.
  Return a null `CExceptionPointer` to continue or an exception to end execution. For a coroutine returning
  `TCFuture<T>`, the check can also return a `TCAsyncResult<T>`. An unset result lets execution continue. A set
  result ends execution. The caller receives the check's value or error after registered asynchronous cleanup.
  A cleanup error replaces a value or is combined with the check's error.
- When a check ends the coroutine on resume, the coroutine skips everything after the suspended `co_await`, including
  code outside the check's scope. Put cleanup that must run even on an initial failure in an `fg_AsyncDestroy` guard
  before the first check. End the check's scope before any later awaits that should run without it.

## Local Command Sessions

Set `MalterlibDistributedAppLocalSocketPrefix` to place the command-line sockets outside the app root. Read
`Documentation/LocalSockets.md` before using it or changing the socket paths.

For local command-line control, register for standard input before calling
`f_RegisterForScreenChange`. Keep a stdin subscription alive while resize notifications
are needed: Windows delivers resize events through the console input queue. Releasing
all stdin subscriptions pauses resize delivery until a reader is registered again.

## Safety Considerations

### Coroutine Safety

```cpp
// INVALID: TCFuture coroutines cannot take reference parameters (compile error)
TCFuture<void> f_Invalid(CStr const &_Str);

// SAFE: Pass by value (preferred for all TCFuture coroutines)
TCFuture<void> f_Safe(CStr _Str)
{
	co_await fg_Timeout(1.0);
	DConOut("{}\n", _Str); // Safe
	co_return {};
}

// UNSAFE: Reference parameters after suspension
TCUnsafeFuture<void> f_Unsafe(CStr const &_Str)
{
	co_await fg_Timeout(1.0);
	DConOut("{}\n", _Str); // _Str may be invalid!
	co_return {};
}

// SAFE (for TCUnsafeFuture): copy before the first suspension
TCUnsafeFuture<void> f_SafeStore(CStr const &_Str)
{
	CStr Copy = _Str; // Store before suspension
	co_await fg_Timeout(1.0);
	DConOut("{}\n", Copy); // Safe
	co_return {};
}
```

### Thread Safety

```cpp
// UNSAFE: Accessing actor internals outside actor
TCActor<CMyActor> Actor;
// Actor->m_Value = 5; // Compile error - good!

// SAFE: All access through actor calls
co_await Actor(&CMyActor::f_SetValue, 5);

// UNSAFE: Capturing 'this' in blocking dispatch
auto BlockingActorCheckout = fg_BlockingActor();
co_await
	(
		g_Dispatch(BlockingActorCheckout) / [this]()
		{
			m_Value++; // Race condition!
		}
	)
;

// SAFE: No shared state in blocking dispatch
int32 LocalCopy = m_Value;
auto BlockingActorCheckout = fg_BlockingActor();
int32 Result = co_await
	(
		g_Dispatch(BlockingActorCheckout) / [LocalCopy]()
		{
			return LocalCopy + 1; // Safe
		}
	)
;
m_Value = Result;
```

### Error Handling with Coroutines

If an exception escapes a `TCFuture` coroutine without a matching capture, the process can terminate.
Return errors with `co_return DMibErrorInstance(...)` or let a failed `co_await` propagate its error.

To capture exceptions throughout the coroutine, start it with `co_await ECoroutineFlag_CaptureExceptions;`.
Use `ECoroutineFlag_CaptureMalterlibExceptions` instead if only Malterlib exceptions should become error results.

Without capture, the following call can terminate the process if `f_ToString` throws.

```cpp
CStr ExtraInfo = Version.m_ExtraInfo.f_ToString(nullptr);
```

To capture exceptions just for that call, keep a capture scope alive around it. If `f_ToString` throws,
the caller receives an error. The `%` expression adds context to exceptions derived from `CExceptionBase`
and passes other exceptions through unchanged.

```cpp
CStr ExtraInfo;
{
	auto CaptureScope = co_await (g_CaptureExceptions % "Error encoding extra info");
	ExtraInfo = Version.m_ExtraInfo.f_ToString(nullptr);
}

// INCORRECT: co_await in catch block (compilation error)
try
{
	Json = CEJsonSorted::fs_FromString(Input);
}
catch (NException::CException const &_Exception)
{
	co_await _pCommandLine->f_StdErr("Error: {}\n"_f << _Exception); // ERROR!
	co_return 1;
}

// CORRECT: Use g_CaptureExceptions
{
	auto CaptureScope = co_await (g_CaptureExceptions % "Error parsing JSON");
	Json = CEJsonSorted::fs_FromString(Input);
}

// INCORRECT: Wrong operator precedence with % and co_await
auto BlockingActorCheckout = fg_BlockingActor();
CStr Result = co_await
	(
		g_Dispatch(BlockingActorCheckout) / [Path]() -> CStr
		{
			return CFile::fs_ReadStringFromFile(Path);
		}
	) % "Error reading file"  // ERROR: % applied after co_await
;

// CORRECT: Parenthesize the % operator
auto BlockingActorCheckout = fg_BlockingActor();
CStr Result = co_await
	(
		g_Dispatch(BlockingActorCheckout) / [Path]() -> CStr
		{
			return CFile::fs_ReadStringFromFile(Path);
		}
		% "Error reading file"  // Correct: % applied to future before co_await
	)
;

```

## Testing

```bash
# Run all concurrency tests
/opt/Deploy/Tests/RunAllTests --paths '["Malterlib/Concurrency*"]'

# Run specific test suites
/opt/Deploy/Tests/RunAllTests --paths '["Malterlib/Concurrency/Actor*"]'
/opt/Deploy/Tests/RunAllTests --paths '["Malterlib/Concurrency/Coroutines*"]'
/opt/Deploy/Tests/RunAllTests --paths '["Malterlib/Concurrency/DistributedActor*"]'
```

## Dependencies

The Concurrency module depends on:
- **Core** - Basic types and utilities
- **Thread** - Threading primitives
- **Storage** - Memory management and smart pointers
- **Function** - Function wrappers and delegates
- **Exception** - Exception handling
- **Container** - Data structures
- **Database** - For distributed app persistence (indirect)
- **Web** - For distributed communication (indirect)
- **Cryptography** - For secure distributed communication (indirect)

## Configuration

Build configuration properties (UserSettings.MSettings):
```cpp
// Enable debug features
MalterlibConcurrency_DebugActorCallstacks true  // Track call stacks
MalterlibConcurrency_DebugBlockDestroy true     // Debug block destruction
MalterlibConcurrency_DebugFutures true          // Future reference debugging
MalterlibConcurrency_DebugUnobservedException true // Unobserved exceptions
MalterlibConcurrency_DebugSubscriptions true    // Subscription logging
```

## Common Pitfalls

1. **Blocking in Actors**: Never block in actor code - use `fg_BlockingActor()` for I/O
2. **Dangling References**: Use value semantics or ensure lifetime with subscriptions
3. **Unobserved Results**: Always observe async results to catch exceptions
4. **TCFuture References**: Reference parameters are rejected by the compiler
5. **TCFutureUnsace References**: Always pass by value or move data before the first `co_await`
6. **Cross-Actor Access**: Never access actor internals directly
7. **Forgotten co_return**: Always end coroutines with `co_return {};` for void
8. **Race Conditions**: Don't share mutable state between actors without synchronization
9. **Deadlocks**: Avoid circular actor dependencies
10. **co_await in catch blocks**: Cannot use `co_await` in catch handlers - use `g_CaptureExceptions` instead
11. **Exception message operator precedence**: When using `% "message"` with `co_await`, parenthesize properly: `co_await ((...) % "message")`
12. **Uncaught exceptions** can terminate the process. Use a matching capture scope or coroutine flag around code that can throw.

## Advanced Features

### Manager Singletons

```cpp
// Created on first use and destroyed by the concurrency manager, in reverse creation
// order, before it waits for the remaining actors to disappear. The create function
// runs under the singleton lock and may ask the manager for other singletons
TCWrapped<TCActor<CMyActor>> fg_GetSharedMyActor(CConcurrencyManager &_Manager)
{
	return _Manager.f_GetSingleton<CMyActor>
		(
			[&_Manager]
			{
				return _Manager.f_ConstructActor(fg_Construct<CMyActor>());
			}
		)
	;
}

TCFuture<void> f_UseSharedMyActor()
{
	// A manager that has started destroying resolves this coroutine with that error
	TCActor<CMyActor> MyActor = co_await fg_GetSharedMyActor(fg_ConcurrencyManager());

	co_await MyActor(&CMyActor::f_Work);
	co_return {};
}
```

Singletons are actors, one per actor type per manager. Users of a shared actor release
their reference instead of destroying the actor. The wrapped result carries the error
for a manager that is already destroying, so awaiting it forwards that error without a
catch; outside a coroutine, unpacking the result throws it instead.

### Thread Creation From Lowered Threads

`fg_RunApp` serves Linux thread creation for lowered threads from its run loop through
`CRunLoopThreadSpawnServer`. See `../Core/Documentation/ThreadPriority.md` before holding one on
another run loop.

### Weak Actor References
```cpp
TCWeakActor<CMyActor> WeakRef = Actor;
if (auto StrongRef = WeakRef.f_Lock())
	co_await StrongRef(&CMyActor::f_Function);
```

### Async Generators
```cpp
TCAsyncGenerator<int32> f_GenerateNumbers()
{
	for (int32 i = 0; i < 10; ++i)
	{
		co_yield i;
		co_await fg_Timeout(0.1);
	}
}

TCFuture<void> f_ConsumeNumbers()
{
	for (auto iIterator = co_await f_GenerateNumbers().f_GetIterator(); iIterator;  co_await ++iIterator)
	{
		DConOut("Number: {}\n", *iIterator);
	}

	co_return {};
}
```

### Performance Optimization
- Use `f_DiscardResult()` when you don't need the result
- Batch operations when possible to reduce actor calls
- Use `TCFutureVector` for parallel operations
- Consider actor granularity - too many actors add overhead
