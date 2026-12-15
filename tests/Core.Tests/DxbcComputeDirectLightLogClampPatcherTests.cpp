#include "Core/ComputeDirectLightShaderIdentity.h"
#include "Core/DxbcComputeDirectLightLogClampPatcher.h"
#include "Core/DxbcHashWriter.h"
#include "Core/DxbcInspector.h"
#include "TestShaderFixtures.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <vector>

#ifndef NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT
#	error "NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT must point to the read-only compute direct-light reference root."
#endif

namespace
{
	using Bytes = std::vector<std::byte>;
	using NaNBuster::DxbcContainerView;

	constexpr std::array<std::uint32_t, 21> kExpectedClamp{
		0x07000034u, 0x00100082u, 2, 0x0010003Au, 2, 0x00004001u, 0,
		0x07000034u, 0x00100042u, 3, 0x0010002Au, 3, 0x00004001u, 0,
		0x07000034u, 0x00100082u, 3, 0x0010003Au, 3, 0x00004001u, 0,
	};
	int g_failures = 0;

	void Check(bool condition, const char* expression, const char* file, int line)
	{
		if (!condition) {
			++g_failures;
			std::cerr << "FAILED: " << expression << " (" << file << ':' << line << ")\n";
		}
	}

#define CHECK(expression) Check((expression), #expression, __FILE__, __LINE__)

	auto GetU32(NaNBuster::ByteView bytes, std::size_t offset) -> std::uint32_t
	{
		return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(bytes[offset])) |
			(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(bytes[offset + 1])) << 8) |
			(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(bytes[offset + 2])) << 16) |
			(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(bytes[offset + 3])) << 24);
	}

	void SetU32(Bytes& bytes, std::size_t offset, std::uint32_t value)
	{
		for (unsigned i = 0; i < 4; ++i) {
			bytes[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
		}
	}

	auto Inspect(const Bytes& bytes) -> std::expected<DxbcContainerView, NaNBuster::DxbcError>
	{
		return NaNBuster::DxbcInspector{}.Inspect(NaNBuster::TestFixtures::AsByteView(bytes));
	}

	auto ShaderChunk(const DxbcContainerView& container) -> const NaNBuster::DxbcChunkDescriptor&
	{
		for (const auto& chunk : container.Chunks()) {
			if (chunk.FourCC == 0x58454853u || chunk.FourCC == 0x52444853u) {
				return chunk;
			}
		}
		std::abort();
	}

	auto TempCount(const DxbcContainerView& container) -> std::uint32_t
	{
		for (const auto& instruction : container.Instructions()) {
			if (instruction.Opcode == 104) {
				return GetU32(container.OriginalBytes(), container.ShaderStreamFileOffset() + (instruction.TokenOffset + 1) * 4);
			}
		}
		return 0;
	}

	auto Anchors(const DxbcContainerView& container) -> std::vector<std::size_t>
	{
		std::vector<std::size_t> result;
		const auto instructions = container.Instructions();
		for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
			if (instructions[i].Opcode == 17 && instructions[i + 1].Opcode == 17 && instructions[i + 2].Opcode == 17 &&
				instructions[i + 3].Opcode == 47 && instructions[i + 4].Opcode == 47 && instructions[i + 5].Opcode == 47 &&
				instructions[i + 6].Opcode == 56 && instructions[i + 7].Opcode == 25) {
				result.push_back(i);
			}
		}
		return result;
	}

	bool HasClamp(const DxbcContainerView& container)
	{
		const auto instructions = container.Instructions();
		for (std::size_t i = 0; i + 2 < instructions.size(); ++i) {
			bool matches = true;
			for (std::size_t token = 0; token < kExpectedClamp.size(); ++token) {
				const std::size_t offset = container.ShaderStreamFileOffset() + (instructions[i].TokenOffset + token) * 4;
				matches = matches && GetU32(container.OriginalBytes(), offset) == kExpectedClamp[token];
			}
			if (matches) {
				return true;
			}
		}
		return false;
	}

	void CheckRemainder(
		const Bytes& original,
		const Bytes& corrected,
		const DxbcContainerView& originalContainer,
		std::size_t insertionFile)
	{
		const auto& shader = ShaderChunk(originalContainer);
		auto allowed = [&](std::size_t offset) {
			if ((offset >= 24 && offset < 28) || (offset >= shader.Offset + 4 && offset < shader.Offset + 16)) {
				return true;
			}
			for (std::size_t i = 0; i < originalContainer.Chunks().size(); ++i) {
				if (originalContainer.Chunks()[i].Offset > shader.Offset && offset >= 32 + i * 4 && offset < 36 + i * 4) {
					return true;
				}
			}
			return false;
		};
		for (std::size_t i = 0; i < insertionFile; ++i) {
			if (!allowed(i)) {
				CHECK(corrected[i] == original[i]);
			}
		}
		for (std::size_t i = insertionFile; i < original.size(); ++i) {
			if (!allowed(i)) {
				CHECK(corrected[i + 84] == original[i]);
			}
		}
	}

	auto Original() -> Bytes
	{
		return NaNBuster::TestFixtures::LoadBinaryFile(
			(std::filesystem::path(NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT) /
				NaNBuster::ComputeDirectLightReferenceStem / "original.dxbc").string());
	}

	void RealTargetTests()
	{
		const auto original = Original();
		CHECK(original.size() == 7288);
		const auto container = Inspect(original);
		CHECK(container.has_value());
		if (!container) {
			return;
		}
		CHECK(container->Instructions().size() == 277);
		CHECK(TempCount(*container) == 24);
		const auto anchors = Anchors(*container);
		CHECK(anchors.size() == 2);
		CHECK(!anchors.empty() && anchors[0] == 72);

		const NaNBuster::DxbcComputeDirectLightLogClampPatcher patcher;
		auto result = patcher.Patch(*container);
		CHECK(result.has_value());
		if (!result) {
			std::cerr << "patch_error=" << static_cast<int>(result.error().Code) << " offset=" << result.error().Offset << '\n';
			for (std::size_t i = 72; i <= 80; ++i) {
				const auto& instruction = container->Instructions()[i];
				std::cerr << "instruction=" << i << " opcode=" << instruction.Opcode << " length=" << instruction.TokenLength << " tokens=";
				for (std::size_t token = 0; token < instruction.TokenLength; ++token) {
					std::cerr << std::hex << GetU32(original, container->ShaderStreamFileOffset() + (instruction.TokenOffset + token) * 4) << ',' << std::dec;
				}
				std::cerr << '\n';
			}
			return;
		}
		CHECK(result->Bytes.size() == 7372);
		CHECK(result->InsertedTokenCount == 21);
		CHECK(result->OriginalTempCount == 24);
		CHECK(result->InsertionTokenOffset == container->Instructions()[75].TokenOffset);
		for (std::size_t token = 0; token < kExpectedClamp.size(); ++token) {
			CHECK(GetU32(result->Bytes, result->InsertionFileOffset + token * 4) == kExpectedClamp[token]);
		}
		CheckRemainder(original, result->Bytes, *container, result->InsertionFileOffset);

		const auto correctedContainer = Inspect(result->Bytes);
		CHECK(correctedContainer.has_value());
		if (correctedContainer) {
			CHECK(correctedContainer->Instructions().size() == 280);
			CHECK(correctedContainer->ShaderTokenCount() == container->ShaderTokenCount() + 21);
			CHECK(TempCount(*correctedContainer) == 24);
			CHECK(HasClamp(*correctedContainer));
		}
		auto repeat = patcher.Patch(*container);
		CHECK(repeat.has_value() && repeat->Bytes == result->Bytes);
		auto finalized = NaNBuster::DxbcHashWriter{}.Write(result->Bytes);
		CHECK(finalized.has_value());
		CHECK(GetU32(result->Bytes, 4) != GetU32(original, 4));
	}

	void RejectionTests()
	{
		const auto original = Original();
		const auto container = Inspect(original);
		CHECK(container.has_value());
		if (!container) {
			return;
		}
		const NaNBuster::DxbcComputeDirectLightLogClampPatcher patcher;

		Bytes oversized = original;
		oversized.push_back(std::byte{ 0 });
		SetU32(oversized, 24, static_cast<std::uint32_t>(oversized.size()));
		auto oversizedContainer = Inspect(oversized);
		CHECK(oversizedContainer.has_value());
		if (oversizedContainer) {
			auto wrongSize = patcher.Patch(*oversizedContainer);
			CHECK(!wrongSize && wrongSize.error().Code == NaNBuster::DxbcErrorCode::TargetSizeMismatch);
		}

		Bytes wrongHashBytes = original;
		wrongHashBytes[4] ^= std::byte{ 0xFF };
		auto wrongHashContainer = Inspect(wrongHashBytes);
		CHECK(wrongHashContainer.has_value());
		if (wrongHashContainer) {
			auto wrongHash = patcher.Patch(*wrongHashContainer);
			CHECK(!wrongHash && wrongHash.error().Code == NaNBuster::DxbcErrorCode::HashMismatch);
		}

		Bytes wrongStageBytes = original;
		SetU32(wrongStageBytes, ShaderChunk(*container).Offset + 8, 0x00000050u);
		auto wrongStageContainer = Inspect(wrongStageBytes);
		CHECK(wrongStageContainer.has_value());
		if (wrongStageContainer) {
			auto wrongStage = patcher.Patch(*wrongStageContainer);
			CHECK(!wrongStage && wrongStage.error().Code == NaNBuster::DxbcErrorCode::TargetRegionMissing);
		}

		Bytes malformed = original;
		SetU32(malformed, container->ShaderStreamFileOffset() + (container->Instructions()[72].TokenOffset + 1) * 4,
			0x00100012u);
		auto malformedContainer = Inspect(malformed);
		CHECK(malformedContainer.has_value());
		if (malformedContainer) {
			auto missing = patcher.Patch(*malformedContainer);
			CHECK(!missing && missing.error().Code == NaNBuster::DxbcErrorCode::TargetRegionMissing);
		}

		Bytes ambiguous = original;
		const auto anchors = Anchors(*container);
		CHECK(anchors.size() == 2);
		if (anchors.size() == 2) {
			for (std::size_t slot = 0; slot < 8; ++slot) {
				const auto source = container->Instructions()[anchors[0] + slot];
				const auto destination = container->Instructions()[anchors[1] + slot];
				CHECK(source.TokenLength == destination.TokenLength);
				for (std::size_t token = 0; token < source.TokenLength; ++token) {
					SetU32(ambiguous,
						container->ShaderStreamFileOffset() + (destination.TokenOffset + token) * 4,
						GetU32(original, container->ShaderStreamFileOffset() + (source.TokenOffset + token) * 4));
				}
			}
			const auto sourceDp3 = container->Instructions()[anchors[0] + 8];
			const auto destinationDp3 = container->Instructions()[anchors[1] + 8];
			const std::size_t destinationOffset = container->ShaderStreamFileOffset() + destinationDp3.TokenOffset * 4;
			SetU32(ambiguous, destinationOffset, (GetU32(original, destinationOffset) & ~0x7FFu) | 16u);
			for (std::size_t token = 1; token <= 2; ++token) {
				SetU32(ambiguous, destinationOffset + token * 4,
					GetU32(original, container->ShaderStreamFileOffset() + (sourceDp3.TokenOffset + token) * 4));
			}
			auto ambiguousContainer = Inspect(ambiguous);
			CHECK(ambiguousContainer.has_value());
			if (ambiguousContainer) {
				auto duplicate = patcher.Patch(*ambiguousContainer);
				CHECK(!duplicate && duplicate.error().Code == NaNBuster::DxbcErrorCode::TargetRegionMissing);
			}
		}

		auto patched = patcher.Patch(*container);
		CHECK(patched.has_value());
		if (patched) {
			auto patchedContainer = Inspect(patched->Bytes);
			CHECK(patchedContainer.has_value());
			if (patchedContainer) {
				auto already = patcher.Patch(*patchedContainer);
				CHECK(!already && already.error().Code == NaNBuster::DxbcErrorCode::AlreadyPatched);
			}
		}
	}
}

auto main() -> int
{
	RealTargetTests();
	RejectionTests();
	if (g_failures != 0) {
		std::cerr << "Core.DxbcComputeDirectLightLogClampPatcher: " << g_failures << " check(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Core.DxbcComputeDirectLightLogClampPatcher: all checks passed (exact OG6109, tokens, remainder, "
				 "rejection, determinism).\n";
	return EXIT_SUCCESS;
}
