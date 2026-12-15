#pragma once

#include "Core/ShaderIdentity.h"

#include <string_view>

namespace NaNBuster
{
	inline constexpr ShaderIdentity ComputeDirectLightTargetIdentity{
		.ShaderUid = "cebde5e2-d5fea30b-434b973c-92e0a977",
		.BytecodeSize = 7288u,
		.EmbeddedHash = {
			std::byte{ 0xe2 }, std::byte{ 0xe5 }, std::byte{ 0xbd }, std::byte{ 0xce },
			std::byte{ 0x0b }, std::byte{ 0xa3 }, std::byte{ 0xfe }, std::byte{ 0xd5 },
			std::byte{ 0x3c }, std::byte{ 0x97 }, std::byte{ 0x4b }, std::byte{ 0x43 },
			std::byte{ 0x77 }, std::byte{ 0xa9 }, std::byte{ 0xe0 }, std::byte{ 0x92 },
		},
		.GfxBoosterHash = 0,
		.AssemblyHash = 0,
	};

	inline constexpr std::string_view ComputeDirectLightReferenceStem = "cebde5e2-d5fea30b-434b973c-92e0a977";
}
