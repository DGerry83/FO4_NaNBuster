#pragma once

#include "Core/DxbcContainer.h"
#include "Core/LambertShaderIdentities.h"

#include <cstddef>
#include <expected>
#include <vector>

namespace NaNBuster
{
	struct DxbcReflectedLightLogClampPatchResult
	{
		std::vector<std::byte> Bytes;
		std::size_t InsertionTokenOffset;
		std::size_t InsertionFileOffset;
		std::size_t InsertedTokenCount;
		std::size_t DirectInsertionTokenOffset;
		std::size_t DirectInsertionFileOffset;
		std::size_t DirectInsertedTokenCount;
		std::size_t OriginalTempCount;
		bool IncludesLambertGuard;
	};

	class DxbcReflectedLightLogClampPatcher final
	{
	public:
		auto Patch(
			const DxbcContainerView& container,
			const LambertShaderIdentity& identity,
			bool includeLambertGuard = false) const
			-> std::expected<DxbcReflectedLightLogClampPatchResult, DxbcError>;
	};
}
