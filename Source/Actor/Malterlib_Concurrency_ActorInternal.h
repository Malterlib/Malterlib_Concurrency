// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

namespace NMib::NConcurrency
{
	namespace NPrivate
	{
		struct CThisActor;
		template
		<
			bool t_bUnwrapTuple
			, typename t_CHandler
			, typename t_CActor
			, typename t_CResultTypes
			, typename t_CResultIndicies = NMeta::TCConsecutiveIndices<NMeta::gc_TypeList_Len<t_CResultTypes>>
		>
		struct TCCallMutipleActorStorage;

		template <typename tf_CActor>
		tf_CActor *fg_GetInternalActor(DMibReturnsReachable() TCActor<tf_CActor> const &_Actor);

		template <typename tf_CActor>
		tf_CActor *fg_GetInternalActor(DMibReturnsReachable() TCActorInternal<tf_CActor> const &_Actor);
	}

	struct CActorDistributionManagerInternal;
	struct CCurrentActorScope;
	struct CCurrentlyProcessingActorScope;
	struct CDistributedActorProtocolVersions;

	template <typename t_CActor>
	struct align_cacheline TCActorInternal : public t_CActor::CActorHolder
	{
		TCActorInternal(CConcurrencyManager *_pConcurrencyManager, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData);

		template <typename tf_CP0>
		TCActorInternal(CConcurrencyManager *_pConcurrencyManager, NStorage::TCSharedPointer<ICDistributedActorData> &&_pDistributedActorData, tf_CP0 &&_P0);
		~TCActorInternal();

		DMibReturnsReachable() inline_always t_CActor &f_AccessInternal();
		DMibReturnsReachable() inline_always t_CActor const &f_AccessInternal() const;

		inline_always CConcurrencyManager &f_ConcurrencyManager() const;
		inline_always EPriority f_GetPriority() const;

		template <typename ...tfp_CInterface>
		auto f_Publish(NStr::CStr const &_Namespace, fp32 _WaitForPublicationsTimeout);

		template <typename ...tfp_CInterface>
		auto f_PublishWithVersion(NStr::CStr const &_Namespace, CDistributedActorProtocolVersions const &_Versions, fp32 _WaitForPublicationsTimeout);

		template <typename ...tfp_CInterface>
		auto f_ShareInterface();

		template <typename ...tfp_CInterface>
		auto f_ShareInterfaceWithVersion(CDistributedActorProtocolVersions const &_Versions);

		uint32 f_InterfaceVersion();

		static constexpr bool mc_bAllowInternalAccess = t_CActor::mc_bAllowInternalAccess;

	private:
		template <typename t_CActor2>
		friend struct TCActor;

		template <typename t_CActor0>
		friend struct TCActorInternal;

		friend struct CConcurrencyManager;

		template <typename t_CType2, typename ...tp_COptions2>
		friend struct NStorage::TCSharedPointer;

		friend struct NPrivate::CThisActor;

		friend struct CActorDistributionManagerInternal;

		template <bool t_bUnwrapTuple, typename t_CHandler2, typename t_CActor2, typename t_CResultTypes2, typename t_CResultIndicies2>
		friend struct NPrivate::TCCallMutipleActorStorage;

		template <typename tf_CActor>
		friend tf_CActor *NPrivate::fg_GetInternalActor(DMibReturnsReachable() TCActor<tf_CActor> const &_Actor);

		template <typename tf_CActor>
		friend tf_CActor *NPrivate::fg_GetInternalActor(DMibReturnsReachable() TCActorInternal<tf_CActor> const &_Actor);

		friend struct CActorHolder;
		friend struct CCurrentActorScope;
		friend struct CCurrentlyProcessingActorScope;

		using CSuper = typename t_CActor::CActorHolder;

		TCActorInternal *fp_GetThis();
		TCActorInternal<CActor> *fp_GetRealActor(NConcurrency::CActorHolder *_pActorInternal) const override;

		alignas(t_CActor) uint8 mp_ActorMemory[sizeof(t_CActor)];
	};

	template <typename tf_CToDelete>
	void fg_DeleteWeakObject(CInternalActorAllocator &_Allocator, tf_CToDelete *_pObject)
		requires (NTraits::cIsBaseOf<tf_CToDelete, NConcurrency::CActorHolder>)
	;
}
