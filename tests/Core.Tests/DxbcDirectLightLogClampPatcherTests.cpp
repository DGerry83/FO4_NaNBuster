#include "Core/AEShaderVariantIdentities.h"
#include "Core/DxbcAnisotropicSpecularClampPatcher.h"
#include "Core/DxbcHashWriter.h"
#include "Core/DxbcInspector.h"
#include "Core/DxbcLambertGuardPatcher.h"
#include "Core/DxbcDirectLightLogClampPatcher.h"
#include "TestShaderFixtures.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <vector>

#ifndef NANBUSTER_LAMBERT_REFERENCE_ROOT
#	error "NANBUSTER_LAMBERT_REFERENCE_ROOT must point to the read-only Lambert reference root."
#endif
#ifndef NANBUSTER_AE_REFERENCE_ROOT
#	error "NANBUSTER_AE_REFERENCE_ROOT must point to the read-only AE reference root."
#endif

namespace
{
	using Bytes = std::vector<std::byte>;
	using NaNBuster::DxbcContainerView;
	using NaNBuster::DxbcErrorCode;
	using NaNBuster::LambertShaderIdentity;

	constexpr std::array<std::uint32_t, 21> kExpectedFirstClamp{
		0x07000034u, 0x00100042u, 0, 0x0010002Au, 0, 0x00004001u, 0,
		0x07000034u, 0x00100082u, 0, 0x0010003Au, 0, 0x00004001u, 0,
		0x07000034u, 0x00100082u, 5, 0x0010003Au, 5, 0x00004001u, 0,
	};
	constexpr std::array<std::uint32_t, 21> kExpectedSecondClamp{
		0x07000034u, 0x00100082u, 9, 0x0010003Au, 9, 0x00004001u, 0,
		0x07000034u, 0x00100012u, 11, 0x0010000Au, 11, 0x00004001u, 0,
		0x07000034u, 0x00100012u, 10, 0x0010000Au, 10, 0x00004001u, 0,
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

	auto GetU32(const Bytes& bytes, std::size_t offset) -> std::uint32_t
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
				const auto& stream = container.ShaderStream();
				return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[(instruction.TokenOffset + 1) * 4]));
			}
		}
		return 0;
	}

	auto FindAnchor(const DxbcContainerView& container) -> std::size_t
	{
		const auto instructions = container.Instructions();
		for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
			if (instructions[i].Opcode == 17 && instructions[i + 1].Opcode == 17 && instructions[i + 2].Opcode == 17 &&
				instructions[i + 3].Opcode == 47 && instructions[i + 4].Opcode == 47 && instructions[i + 5].Opcode == 47 &&
				instructions[i + 6].Opcode == 56 && instructions[i + 7].Opcode == 25 && instructions[i + 8].Opcode == 16) {
				return i;
			}
		}
		return instructions.size();
	}

	auto FindSecondAnchor(const DxbcContainerView& container) -> std::size_t
	{
		const auto instructions = container.Instructions();
		for (std::size_t i = 0; i + 9 < instructions.size(); ++i) {
			if (instructions[i].Opcode == 17 && instructions[i + 1].Opcode == 17 && instructions[i + 2].Opcode == 17 &&
				instructions[i + 3].Opcode == 47 && instructions[i + 4].Opcode == 47 && instructions[i + 5].Opcode == 47 &&
				instructions[i + 6].Opcode == 56 && instructions[i + 7].Opcode == 25 &&
				instructions[i + 8].Opcode == 56 && instructions[i + 9].Opcode == 56) {
				return i;
			}
		}
		return instructions.size();
	}

	template <std::size_t N>
	bool HasClamp(const DxbcContainerView& container, const std::array<std::uint32_t, N>& expected)
	{
		const auto instructions = container.Instructions();
		const auto& stream = container.ShaderStream();
		for (std::size_t i = 0; i + 2 < instructions.size(); ++i) {
			bool matches = true;
			for (std::size_t token = 0; token < expected.size(); ++token) {
				const std::size_t offset = (instructions[i].TokenOffset + token) * 4;
				const auto actual = static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset])) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 1])) << 8) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 2])) << 16) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 3])) << 24);
				matches = matches && actual == expected[token];
			}
			if (matches) {
				return true;
			}
		}
		return false;
	}

	auto InsertRawTokens(const Bytes& original, std::size_t insertionTokenOffset, const Bytes& inserted) -> Bytes
	{
		auto container = Inspect(original);
		if (!container) {
			return {};
		}
		const auto& shader = ShaderChunk(*container);
		const std::size_t insertionFile = container->ShaderStreamFileOffset() + insertionTokenOffset * 4;
		Bytes result;
		result.reserve(original.size() + inserted.size());
		result.insert(result.end(), original.begin(), original.begin() + insertionFile);
		result.insert(result.end(), inserted.begin(), inserted.end());
		result.insert(result.end(), original.begin() + insertionFile, original.end());
		SetU32(result, 24, static_cast<std::uint32_t>(result.size()));
		for (std::size_t i = 0; i < container->Chunks().size(); ++i) {
			if (container->Chunks()[i].Offset > shader.Offset) {
				SetU32(result, 32 + i * 4, GetU32(result, 32 + i * 4) + static_cast<std::uint32_t>(inserted.size()));
			}
		}
		SetU32(result, shader.Offset + 4, shader.Size + static_cast<std::uint32_t>(inserted.size()));
		SetU32(result, shader.Offset + 12,
			container->ShaderTokenCount() + 2 + static_cast<std::uint32_t>(inserted.size() / 4));
		return result;
	}

	void MatchIdentityToBytes(LambertShaderIdentity& identity, const Bytes& bytes)
	{
		identity.Identity.BytecodeSize = static_cast<std::uint32_t>(bytes.size());
		for (std::size_t i = 0; i < identity.Identity.EmbeddedHash.size(); ++i) {
			identity.Identity.EmbeddedHash[i] = bytes[i + 4];
		}
	}

	template <std::size_t N>
	auto RawBytes(const std::array<std::uint32_t, N>& tokens) -> Bytes
	{
		Bytes bytes;
		bytes.reserve(N * sizeof(std::uint32_t));
		for (const auto token : tokens) {
			for (unsigned i = 0; i < 4; ++i) {
				bytes.push_back(static_cast<std::byte>((token >> (8 * i)) & 0xFFu));
			}
		}
		return bytes;
	}

	void CheckRemainder(
		const Bytes& base,
		const Bytes& corrected,
		const DxbcContainerView& baseContainer,
		std::size_t firstInsertionToken,
		std::size_t secondInsertionToken)
	{
		const auto withSecond = InsertRawTokens(base, secondInsertionToken, RawBytes(kExpectedSecondClamp));
		CHECK(!withSecond.empty());
		const auto expected = InsertRawTokens(withSecond, firstInsertionToken, RawBytes(kExpectedFirstClamp));
		CHECK(!expected.empty());
		CHECK(corrected == expected);
		CHECK(baseContainer.Instructions().size() + 6 == Inspect(corrected)->Instructions().size());
	}

	void RealTargetTests()
	{
		const std::filesystem::path ogRoot = NANBUSTER_LAMBERT_REFERENCE_ROOT;
		const std::filesystem::path aeRoot = NANBUSTER_AE_REFERENCE_ROOT;
		const std::array<LambertShaderIdentity, 2> identities{
			NaNBuster::LambertShaderIdentities[9],
			NaNBuster::AELambertShaderIdentities[9],
		};
		const std::array<std::filesystem::path, 2> roots{ ogRoot, aeRoot };
		const NaNBuster::DxbcDirectLightLogClampPatcher patcher;
		const NaNBuster::DxbcHashWriter hashWriter;

		for (std::size_t runtime = 0; runtime < identities.size(); ++runtime) {
			const auto& identity = identities[runtime];
			const auto original = NaNBuster::TestFixtures::LoadBinaryFile(
				(roots[runtime] / identity.ReferenceStem / "original.dxbc").string());
			const auto originalContainer = Inspect(original);
			CHECK(originalContainer.has_value());
			if (!originalContainer) {
				continue;
			}
			CHECK(original.size() == (runtime == 0 ? 26304u : 26292u));
			for (unsigned mode = 0; mode < 4; ++mode) {
				const bool lambert = (mode & 1u) != 0;
				const bool anisotropic = (mode & 2u) != 0;
				auto result = patcher.Patch(*originalContainer, identity, lambert, anisotropic);
				CHECK(result.has_value());
				if (!result) {
					std::cerr << identity.Identity.ShaderUid << " mode=" << mode << " error=" << static_cast<int>(result.error().Code)
							  << " offset=" << result.error().Offset << '\n';
					continue;
				}
				const std::size_t delta = lambert && anisotropic ? 364 : lambert ? 336 : anisotropic ? 196 : 168;
				CHECK(result->Bytes.size() == original.size() + delta);
				const std::size_t expected = runtime == 0 ?
					(lambert && anisotropic ? 26668 : lambert ? 26640 : anisotropic ? 26500 : 26472) :
					(lambert && anisotropic ? 26656 : lambert ? 26628 : anisotropic ? 26488 : 26460);
				CHECK(result->Bytes.size() == expected);
				CHECK(result->InsertedTokenCount == delta / 4);
				CHECK(result->OriginalTempCount == TempCount(*originalContainer));
				CHECK(result->IncludesLambertGuard == lambert);
				CHECK(result->IncludesAnisotropicClamp == anisotropic);

				Bytes base = original;
				if (anisotropic) {
					auto anisotropicIdentity = identity;
					anisotropicIdentity.Identity.ShaderUid = NaNBuster::LambertShaderIdentities[9].Identity.ShaderUid;
					auto patched = NaNBuster::DxbcAnisotropicSpecularClampPatcher{}.Patch(
						*originalContainer, anisotropicIdentity, lambert);
					CHECK(patched.has_value());
					if (patched) {
						base = std::move(patched->Bytes);
					}
				} else if (lambert) {
					auto patched = NaNBuster::DxbcLambertGuardPatcher{}.Patch(*originalContainer, identity);
					CHECK(patched.has_value());
					if (patched) {
						base = std::move(patched->Bytes);
					}
				}
				const auto baseContainer = Inspect(base);
				const auto correctedContainer = Inspect(result->Bytes);
				CHECK(baseContainer.has_value());
				CHECK(correctedContainer.has_value());
				if (!baseContainer || !correctedContainer) {
					continue;
				}
				CHECK(correctedContainer->Instructions().size() == baseContainer->Instructions().size() + 6);
				CHECK(correctedContainer->ShaderTokenCount() == baseContainer->ShaderTokenCount() + 42);
				CHECK(TempCount(*correctedContainer) == TempCount(*baseContainer));
				CHECK(TempCount(*correctedContainer) == TempCount(*originalContainer) + (lambert ? 2u : 0u));
				CHECK(HasClamp(*correctedContainer, kExpectedFirstClamp));
				CHECK(HasClamp(*correctedContainer, kExpectedSecondClamp));
				const auto firstAnchor = FindAnchor(*baseContainer);
				const auto secondAnchor = FindSecondAnchor(*baseContainer);
				CHECK(firstAnchor != baseContainer->Instructions().size());
				CHECK(secondAnchor != baseContainer->Instructions().size());
				CHECK(result->InsertionTokenOffset == baseContainer->Instructions()[firstAnchor + 3].TokenOffset);
				const auto secondInsertionFile = baseContainer->ShaderStreamFileOffset() +
					baseContainer->Instructions()[secondAnchor + 3].TokenOffset * 4 + kExpectedFirstClamp.size() * 4;
				for (std::size_t token = 0; token < kExpectedFirstClamp.size(); ++token) {
					CHECK(GetU32(result->Bytes, result->InsertionFileOffset + token * 4) == kExpectedFirstClamp[token]);
					CHECK(GetU32(result->Bytes, secondInsertionFile + token * 4) == kExpectedSecondClamp[token]);
				}
				CheckRemainder(
					base,
					result->Bytes,
					*baseContainer,
					baseContainer->Instructions()[firstAnchor + 3].TokenOffset,
					baseContainer->Instructions()[secondAnchor + 3].TokenOffset);

				auto repeat = patcher.Patch(*originalContainer, identity, lambert, anisotropic);
				CHECK(repeat.has_value() && repeat->Bytes == result->Bytes);
				auto finalized = hashWriter.Write(result->Bytes);
				CHECK(finalized.has_value());
				CHECK(GetU32(result->Bytes, 4) != GetU32(original, 4));
			}
		}
	}

	void RejectionTests()
	{
		const std::filesystem::path root = NANBUSTER_LAMBERT_REFERENCE_ROOT;
		const auto identity = NaNBuster::LambertShaderIdentities[9];
		const auto original = NaNBuster::TestFixtures::LoadBinaryFile((root / identity.ReferenceStem / "original.dxbc").string());
		const auto container = Inspect(original);
		CHECK(container.has_value());
		if (!container) {
			return;
		}
		const NaNBuster::DxbcDirectLightLogClampPatcher patcher;

		auto wrongSizeIdentity = identity;
		--wrongSizeIdentity.Identity.BytecodeSize;
		auto wrongSize = patcher.Patch(*container, wrongSizeIdentity);
		CHECK(!wrongSize && wrongSize.error().Code == DxbcErrorCode::TargetSizeMismatch);

		Bytes wrongHashBytes = original;
		wrongHashBytes[4] ^= std::byte{ 0xFF };
		auto wrongHashContainer = Inspect(wrongHashBytes);
		auto wrongHash = patcher.Patch(*wrongHashContainer, identity);
		CHECK(!wrongHash && wrongHash.error().Code == DxbcErrorCode::HashMismatch);

		auto wrongStageIdentity = identity;
		wrongStageIdentity.Stage = NaNBuster::LambertShaderStage::Compute;
		auto wrongStage = patcher.Patch(*container, wrongStageIdentity);
		CHECK(!wrongStage && wrongStage.error().Code == DxbcErrorCode::TargetRegionMissing);

		const auto otherIdentity = NaNBuster::LambertShaderIdentities[4];
		const auto otherBytes = NaNBuster::TestFixtures::LoadBinaryFile(
			(root / otherIdentity.ReferenceStem / "original.dxbc").string());
		auto otherContainer = Inspect(otherBytes);
		auto other = patcher.Patch(*otherContainer, otherIdentity);
		CHECK(!other && other.error().Code == DxbcErrorCode::HashMismatch);

		auto patched = patcher.Patch(*container, identity);
		CHECK(patched.has_value());
		if (patched) {
			auto patchedContainer = Inspect(patched->Bytes);
			auto patchedIdentity = identity;
			MatchIdentityToBytes(patchedIdentity, patched->Bytes);
			auto already = patcher.Patch(*patchedContainer, patchedIdentity);
			CHECK(!already && already.error().Code == DxbcErrorCode::AlreadyPatched);
		}

		const std::size_t anchor = FindAnchor(*container);
		const std::size_t secondAnchor = FindSecondAnchor(*container);
		if (anchor == container->Instructions().size() || secondAnchor == container->Instructions().size()) {
			CHECK(anchor != container->Instructions().size());
			CHECK(secondAnchor != container->Instructions().size());
			return;
		}
		const auto firstOnly = InsertRawTokens(
			original, container->Instructions()[anchor + 3].TokenOffset, RawBytes(kExpectedFirstClamp));
		auto firstOnlyContainer = Inspect(firstOnly);
		auto firstOnlyIdentity = identity;
		MatchIdentityToBytes(firstOnlyIdentity, firstOnly);
		auto alreadyFirst = patcher.Patch(*firstOnlyContainer, firstOnlyIdentity);
		CHECK(!alreadyFirst && alreadyFirst.error().Code == DxbcErrorCode::AlreadyPatched);

		const auto secondOnly = InsertRawTokens(
			original, container->Instructions()[secondAnchor + 3].TokenOffset, RawBytes(kExpectedSecondClamp));
		auto secondOnlyContainer = Inspect(secondOnly);
		auto secondOnlyIdentity = identity;
		MatchIdentityToBytes(secondOnlyIdentity, secondOnly);
		auto alreadySecond = patcher.Patch(*secondOnlyContainer, secondOnlyIdentity);
		CHECK(!alreadySecond && alreadySecond.error().Code == DxbcErrorCode::AlreadyPatched);

		Bytes malformed = original;
		const auto destinationOffset = container->ShaderStreamFileOffset() +
			(container->Instructions()[anchor].TokenOffset + 1) * 4;
		SetU32(malformed, destinationOffset, 0x00100012u);
		auto malformedContainer = Inspect(malformed);
		auto malformedIdentity = identity;
		MatchIdentityToBytes(malformedIdentity, malformed);
		auto missing = patcher.Patch(*malformedContainer, malformedIdentity);
		CHECK(!missing && missing.error().Code == DxbcErrorCode::TargetRegionMissing);

		Bytes malformedSecond = original;
		const auto secondDestinationOffset = container->ShaderStreamFileOffset() +
			(container->Instructions()[secondAnchor].TokenOffset + 1) * 4;
		SetU32(malformedSecond, secondDestinationOffset, 0x00100012u);
		auto malformedSecondContainer = Inspect(malformedSecond);
		auto malformedSecondIdentity = identity;
		MatchIdentityToBytes(malformedSecondIdentity, malformedSecond);
		auto missingSecond = patcher.Patch(*malformedSecondContainer, malformedSecondIdentity);
		CHECK(!missingSecond && missingSecond.error().Code == DxbcErrorCode::TargetRegionMissing);

		Bytes sequence;
		const auto& stream = container->ShaderStream();
		for (std::size_t i = anchor; i < anchor + 9; ++i) {
			const auto& instruction = container->Instructions()[i];
			for (std::size_t token = 0; token < instruction.TokenLength; ++token) {
				const std::size_t offset = (instruction.TokenOffset + token) * 4;
				for (std::size_t byte = 0; byte < 4; ++byte) {
					sequence.push_back(stream[offset + byte]);
				}
			}
		}
		auto ambiguous = InsertRawTokens(original, container->Instructions()[anchor + 9].TokenOffset, sequence);
		auto ambiguousContainer = Inspect(ambiguous);
		auto ambiguousIdentity = identity;
		MatchIdentityToBytes(ambiguousIdentity, ambiguous);
		auto duplicate = patcher.Patch(*ambiguousContainer, ambiguousIdentity);
		CHECK(!duplicate && duplicate.error().Code == DxbcErrorCode::TargetRegionMissing);

		Bytes secondSequence;
		for (std::size_t i = secondAnchor; i < secondAnchor + 10; ++i) {
			const auto& instruction = container->Instructions()[i];
			for (std::size_t token = 0; token < instruction.TokenLength; ++token) {
				const std::size_t offset = (instruction.TokenOffset + token) * 4;
				for (std::size_t byte = 0; byte < 4; ++byte) {
					secondSequence.push_back(stream[offset + byte]);
				}
			}
		}
		auto ambiguousSecond = InsertRawTokens(
			original, container->Instructions()[secondAnchor + 10].TokenOffset, secondSequence);
		auto ambiguousSecondContainer = Inspect(ambiguousSecond);
		auto ambiguousSecondIdentity = identity;
		MatchIdentityToBytes(ambiguousSecondIdentity, ambiguousSecond);
		auto duplicateSecond = patcher.Patch(*ambiguousSecondContainer, ambiguousSecondIdentity);
		CHECK(!duplicateSecond && duplicateSecond.error().Code == DxbcErrorCode::TargetRegionMissing);
	}
}

auto main() -> int
{
	RealTargetTests();
	RejectionTests();
	if (g_failures != 0) {
		std::cerr << "Core.DxbcDirectLightLogClampPatcher: " << g_failures << " check(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Core.DxbcDirectLightLogClampPatcher: all checks passed (OG/AE, four modes, dual anchors, remainder, "
				 "rejection, determinism).\n";
	return EXIT_SUCCESS;
}
