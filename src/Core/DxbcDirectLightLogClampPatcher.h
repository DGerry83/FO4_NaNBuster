#pragma once

#include "Core/DxbcContainer.h"
#include "Core/LambertShaderIdentities.h"

#include <cstddef>
#include <expected>
#include <vector>

namespace NaNBuster
{
	struct DxbcDirectLightLogClampPatchResult
	{
		std::vector<std::byte> Bytes;
		std::size_t InsertionTokenOffset;
		std::size_t InsertionFileOffset;
		std::size_t InsertedTokenCount;
		std::size_t OriginalTempCount;
		bool IncludesLambertGuard;
		bool IncludesAnisotropicClamp;
	};

	class DxbcDirectLightLogClampPatcher final
	{
	public:
		auto Patch(
			const DxbcContainerView& container,
			const LambertShaderIdentity& identity,
			bool includeLambertGuard = false,
			bool includeAnisotropicClamp = false) const
			-> std::expected<DxbcDirectLightLogClampPatchResult, DxbcError>;
	};
}
