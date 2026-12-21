#pragma once

#include <cstdint>

#include <RE/Skyrim.h>

// Minimal binary-compatible declaration of Faster HDT-SMP's hdt::PluginInterface (v2.0.0, FSMP 4.1.1).
// Verified against hdtsmp64.dll v4.1.1.0 + hdtsmp64.pdb:
//   - SKSEPlugin_Version.name = "hdtsmp64"
//   - Dispatched at kPostPostLoad via MessagingInterface::Dispatch(0, this, 0, nullptr)
//   - MSVC reverses overloaded virtuals in vftable:
//       [0] dtor
//       [1] getVersionInfo() -> [rcx + 0x08]
//       [2] addListener(PostStepEvent*)  -> [rcx + 0x78]
//       [3] addListener(PreStepEvent*)   -> [rcx + 0x20]
//       [4] removeListener(PostStepEvent*) -> [rcx + 0x78]
//       [5] removeListener(PreStepEvent*)  -> [rcx + 0x20]
namespace hdt
{
	struct btCollisionObject;

	template <class T>
	struct btAlignedObjectArrayRaw
	{
		std::uint8_t  allocatorPad[4];
		std::int32_t  size;
		std::int32_t  capacity;
		std::uint32_t ptrPad;
		T*            data;
		bool          ownsMemory;
		std::uint8_t  tailPad[7];
	};
	static_assert(sizeof(btAlignedObjectArrayRaw<void*>) == 32);
	static_assert(offsetof(btAlignedObjectArrayRaw<void*>, size) == 0x04);
	static_assert(offsetof(btAlignedObjectArrayRaw<void*>, data) == 0x10);

	struct PreStepEvent
	{
		const btAlignedObjectArrayRaw<btCollisionObject*>& objects;
		float                                              timeStep;
	};
	static_assert(sizeof(PreStepEvent) == 16);

	struct PostStepEvent
	{
		const btAlignedObjectArrayRaw<btCollisionObject*>& objects;
		float                                              timeStep;
	};
	static_assert(sizeof(PostStepEvent) == 16);

	class PluginInterface
	{
	public:
		struct Version
		{
			std::int32_t major;
			std::int32_t minor;
			std::int32_t patch;
		};
		static_assert(sizeof(Version) == 12);

		struct VersionInfo
		{
			Version interfaceVersion;
			Version bulletVersion;
		};
		static_assert(sizeof(VersionInfo) == 24);

		virtual ~PluginInterface() = default;
		virtual const VersionInfo& getVersionInfo() const = 0;
		virtual void               addListener(RE::BSTEventSink<PreStepEvent>*) = 0;
		virtual void               addListener(RE::BSTEventSink<PostStepEvent>*) = 0;
		virtual void               removeListener(RE::BSTEventSink<PreStepEvent>*) = 0;
		virtual void               removeListener(RE::BSTEventSink<PostStepEvent>*) = 0;
	};
}
