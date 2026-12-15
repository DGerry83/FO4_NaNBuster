#pragma once

#include "Core/DxbcContainer.h"

#include <cstddef>
#include <expected>
#include <vector>

namespace NaNBuster
{
	struct DxbcComputeDirectLightLogClampPatchResult
	{
		std::vector<std::byte> Bytes;
		std::size_t InsertionTokenOffset;
		std::size_t InsertionFileOffset;
		std::size_t InsertedTokenCount;
		std::size_t OriginalTempCount;
	};

	class DxbcComputeDirectLightLogClampPatcher final
	{
	public:
		auto Patch(const DxbcContainerView& container) const
			-> std::expected<DxbcComputeDirectLightLogClampPatchResult, DxbcError>;
	};
}
