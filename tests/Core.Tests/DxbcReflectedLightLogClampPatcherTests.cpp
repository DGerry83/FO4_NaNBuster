#include "Core/AEShaderVariantIdentities.h"
#include "Core/DxbcHashWriter.h"
#include "Core/DxbcInspector.h"
#include "Core/DxbcLambertGuardPatcher.h"
#include "Core/DxbcReflectedLightLogClampPatcher.h"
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
	using NaNBuster::ByteView;
	using NaNBuster::DxbcContainerView;
	using NaNBuster::DxbcErrorCode;
	using NaNBuster::DxbcInstructionDescriptor;
	using NaNBuster::LambertShaderIdentity;

	constexpr std::size_t kInsertedBytes = 31 * sizeof(std::uint32_t);
	constexpr std::size_t kVectorInsertedBytes = 10 * sizeof(std::uint32_t);
	constexpr std::size_t kDirectInsertedBytes = 21 * sizeof(std::uint32_t);
	constexpr std::size_t kDirectInsertedTokenCount = 21;
	constexpr std::array<std::uint32_t, 10> kExpectedClamp{
		0x0A000034u,
		0x001000E2u,
		0,
		0x00100E56u,
		0,
		0x00004002u,
		0,
		0,
		0,
		0,
	};
	constexpr std::array<std::uint32_t, 21> kExpectedDirectClamp{
		0x07000034u, 0x00100082u, 0, 0x0010003Au, 0, 0x00004001u, 0,
		0x07000034u, 0x00100012u, 1, 0x0010000Au, 1, 0x00004001u, 0,
		0x07000034u, 0x00100022u, 1, 0x0010001Au, 1, 0x00004001u, 0,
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

	void PutU32(Bytes& bytes, std::uint32_t value)
	{
		bytes.push_back(static_cast<std::byte>(value & 0xFFu));
		bytes.push_back(static_cast<std::byte>((value >> 8) & 0xFFu));
		bytes.push_back(static_cast<std::byte>((value >> 16) & 0xFFu));
		bytes.push_back(static_cast<std::byte>((value >> 24) & 0xFFu));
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
				instructions[i + 6].Opcode == 56 && instructions[i + 7].Opcode == 25 && instructions[i + 8].Opcode == 56) {
				return i;
			}
		}
		return instructions.size();
	}

	auto Find5764Anchor(const DxbcContainerView& container) -> std::size_t
	{
		const auto instructions = container.Instructions();
		for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
			if (instructions[i].Opcode == 17 && instructions[i + 1].Opcode == 17 && instructions[i + 2].Opcode == 17 &&
				instructions[i + 3].Opcode == 47 && instructions[i + 4].Opcode == 47 && instructions[i + 5].Opcode == 47 &&
				instructions[i + 6].Opcode == 56 && instructions[i + 7].Opcode == 25 && instructions[i + 8].Opcode == 50) {
				return i;
			}
		}
		return instructions.size();
	}

	auto FindDirectAnchor(const DxbcContainerView& container) -> std::size_t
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

	bool HasDirectClamp(const DxbcContainerView& container)
	{
		const auto instructions = container.Instructions();
		const auto& stream = container.ShaderStream();
		for (std::size_t i = 0; i + 2 < instructions.size(); ++i) {
			if (instructions[i].TokenLength != 7 || instructions[i + 1].TokenLength != 7 || instructions[i + 2].TokenLength != 7) {
				continue;
			}
			bool matches = true;
			for (std::size_t token = 0; token < kExpectedDirectClamp.size(); ++token) {
				const std::size_t offset = (instructions[i].TokenOffset + token) * 4;
				const auto actual = static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset])) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 1])) << 8) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 2])) << 16) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 3])) << 24);
				matches = matches && actual == kExpectedDirectClamp[token];
			}
			if (matches) {
				return true;
			}
		}
		return false;
	}

	bool HasClamp(const DxbcContainerView& container)
	{
		const auto instructions = container.Instructions();
		const auto& stream = container.ShaderStream();
		for (std::size_t i = 0; i + 1 < instructions.size(); ++i) {
			const auto& instruction = instructions[i];
			if (instruction.Opcode != 52 || instruction.TokenLength != 10 || instructions[i + 1].Opcode != 47) {
				continue;
			}
			bool matches = true;
			for (std::size_t token = 0; token < kExpectedClamp.size(); ++token) {
				const std::size_t offset = (instruction.TokenOffset + token) * 4;
				const auto actual = static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset])) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 1])) << 8) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 2])) << 16) |
					(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[offset + 3])) << 24);
				matches = matches && actual == kExpectedClamp[token];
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

	void CheckRemainder(
		const Bytes& base,
		const Bytes& corrected,
		const DxbcContainerView& baseContainer,
		std::size_t directInsertionFile,
		std::size_t insertionFile,
		std::size_t directInsertedBytes = kDirectInsertedBytes,
		std::size_t insertedBytes = kInsertedBytes)
	{
		const auto& shader = ShaderChunk(baseContainer);
		auto allowed = [&](std::size_t offset) {
			if ((offset >= 24 && offset < 28) || (offset >= shader.Offset + 4 && offset < shader.Offset + 16)) {
				return true;
			}
			for (std::size_t i = 0; i < baseContainer.Chunks().size(); ++i) {
				if (baseContainer.Chunks()[i].Offset > shader.Offset && offset >= 32 + i * 4 && offset < 36 + i * 4) {
					return true;
				}
			}
			return false;
		};
		for (std::size_t i = 0; i < directInsertionFile; ++i) {
			if (!allowed(i)) {
				CHECK(corrected[i] == base[i]);
			}
		}
		for (std::size_t i = directInsertionFile; i + directInsertedBytes < insertionFile; ++i) {
			if (!allowed(i)) {
				CHECK(corrected[i + directInsertedBytes] == base[i]);
			}
		}
		for (std::size_t i = insertionFile - directInsertedBytes; i < base.size(); ++i) {
			if (!allowed(i)) {
				CHECK(corrected[i + insertedBytes] == base[i]);
			}
		}
	}

	void RealTargetTests()
	{
		const std::filesystem::path ogRoot = NANBUSTER_LAMBERT_REFERENCE_ROOT;
		const std::filesystem::path aeRoot = NANBUSTER_AE_REFERENCE_ROOT;
		const std::array<LambertShaderIdentity, 2> identities{
			NaNBuster::LambertShaderIdentities[4],
			NaNBuster::AELambertShaderIdentities[4],
		};
		const std::array<std::filesystem::path, 2> roots{ ogRoot, aeRoot };
		const NaNBuster::DxbcReflectedLightLogClampPatcher patcher;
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
			const std::size_t anchor = FindAnchor(*originalContainer);
			CHECK(anchor != originalContainer->Instructions().size());
			if (anchor == originalContainer->Instructions().size()) {
				continue;
			}
			CHECK(original.size() == (runtime == 0 ? 2512u : 2500u));
			for (const bool combined : { false, true }) {
				auto result = patcher.Patch(*originalContainer, identity, combined);
				CHECK(result.has_value());
				if (!result) {
					std::cerr << identity.Identity.ShaderUid << " combined=" << combined
							  << " error=" << static_cast<int>(result.error().Code) << " offset=" << result.error().Offset << '\n';
					continue;
				}
				CHECK(result->Bytes.size() == original.size() + (combined ? 292u : 124u));
				CHECK(result->Bytes.size() == (runtime == 0 ? (combined ? 2804u : 2636u) : (combined ? 2792u : 2624u)));
				CHECK(result->InsertedTokenCount == 31);
				CHECK(result->DirectInsertedTokenCount == 21);
				CHECK(result->OriginalTempCount == TempCount(*originalContainer));
				CHECK(result->IncludesLambertGuard == combined);

				Bytes base = original;
				if (combined) {
					auto guard = NaNBuster::DxbcLambertGuardPatcher{}.Patch(*originalContainer, identity);
					CHECK(guard.has_value());
					if (guard) {
						base = guard->Bytes;
					}
				}
				const auto baseContainer = Inspect(base);
				CHECK(baseContainer.has_value());
				const auto correctedContainer = Inspect(result->Bytes);
				CHECK(correctedContainer.has_value());
				if (!baseContainer || !correctedContainer) {
					continue;
				}
				CHECK(correctedContainer->Instructions().size() == baseContainer->Instructions().size() + 4);
				CHECK(correctedContainer->ShaderTokenCount() == baseContainer->ShaderTokenCount() + 31);
				CHECK(TempCount(*correctedContainer) == TempCount(*baseContainer));
				CHECK(TempCount(*correctedContainer) == TempCount(*originalContainer) + (combined ? 2u : 0u));
				CHECK(HasClamp(*correctedContainer));
				CHECK(HasDirectClamp(*correctedContainer));
				CHECK(result->InsertionTokenOffset == baseContainer->Instructions()[FindAnchor(*baseContainer) + 3].TokenOffset + 21);
				CHECK(result->DirectInsertionTokenOffset == baseContainer->Instructions()[FindDirectAnchor(*baseContainer) + 3].TokenOffset);
				for (std::size_t token = 0; token < kExpectedClamp.size(); ++token) {
					CHECK(GetU32(result->Bytes, result->InsertionFileOffset + token * 4) == kExpectedClamp[token]);
				}
				for (std::size_t token = 0; token < kExpectedDirectClamp.size(); ++token) {
					CHECK(GetU32(result->Bytes, result->DirectInsertionFileOffset + token * 4) == kExpectedDirectClamp[token]);
				}
				CheckRemainder(base, result->Bytes, *baseContainer, result->DirectInsertionFileOffset, result->InsertionFileOffset);

				auto repeat = patcher.Patch(*originalContainer, identity, combined);
				CHECK(repeat.has_value() && repeat->Bytes == result->Bytes);
				auto finalized = hashWriter.Write(result->Bytes);
				CHECK(finalized.has_value());
				CHECK(GetU32(result->Bytes, 4) != GetU32(original, 4));
			}
		}
	}

	void Real5764TargetTests()
	{
		const std::filesystem::path ogRoot = NANBUSTER_LAMBERT_REFERENCE_ROOT;
		const std::filesystem::path aeRoot = NANBUSTER_AE_REFERENCE_ROOT;
		const std::array<LambertShaderIdentity, 2> identities{
			NaNBuster::LambertShaderIdentities[6],
			NaNBuster::AELambertShaderIdentities[6],
		};
		const std::array<std::filesystem::path, 2> roots{ ogRoot, aeRoot };
		const NaNBuster::DxbcReflectedLightLogClampPatcher patcher;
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
			CHECK(original.size() == (runtime == 0 ? 2252u : 2240u));
			for (const bool combined : { false, true }) {
				auto result = patcher.Patch(*originalContainer, identity, combined);
				CHECK(result.has_value());
				if (!result) {
					std::cerr << identity.Identity.ShaderUid << " combined=" << combined
							  << " error=" << static_cast<int>(result.error().Code) << " offset=" << result.error().Offset << '\n';
					continue;
				}
				CHECK(result->Bytes.size() == original.size() + (combined ? 208u : 40u));
				CHECK(result->Bytes.size() == (runtime == 0 ? (combined ? 2460u : 2292u) : (combined ? 2448u : 2280u)));
				CHECK(result->InsertedTokenCount == (combined ? 52u : 10u));
				CHECK(result->DirectInsertedTokenCount == 0);
				CHECK(result->DirectInsertionTokenOffset == 0);
				CHECK(result->DirectInsertionFileOffset == 0);
				CHECK(result->OriginalTempCount == TempCount(*originalContainer));
				CHECK(result->IncludesLambertGuard == combined);

				Bytes base = original;
				if (combined) {
					auto guard = NaNBuster::DxbcLambertGuardPatcher{}.Patch(*originalContainer, identity);
					CHECK(guard.has_value());
					if (guard) {
						base = guard->Bytes;
					}
				}
				const auto baseContainer = Inspect(base);
				const auto correctedContainer = Inspect(result->Bytes);
				CHECK(baseContainer.has_value());
				CHECK(correctedContainer.has_value());
				if (!baseContainer || !correctedContainer) {
					continue;
				}
				CHECK(correctedContainer->Instructions().size() == baseContainer->Instructions().size() + 1);
				CHECK(correctedContainer->ShaderTokenCount() == baseContainer->ShaderTokenCount() + 10);
				CHECK(TempCount(*correctedContainer) == TempCount(*baseContainer));
				CHECK(TempCount(*correctedContainer) == TempCount(*originalContainer) + (combined ? 2u : 0u));
				CHECK(HasClamp(*correctedContainer));
				CHECK(!HasDirectClamp(*correctedContainer));
				CHECK(result->InsertionTokenOffset == baseContainer->Instructions()[Find5764Anchor(*baseContainer) + 3].TokenOffset);
				for (std::size_t token = 0; token < kExpectedClamp.size(); ++token) {
					CHECK(GetU32(result->Bytes, result->InsertionFileOffset + token * 4) == kExpectedClamp[token]);
				}
				CheckRemainder(base, result->Bytes, *baseContainer,
					result->InsertionFileOffset, result->InsertionFileOffset, 0, kVectorInsertedBytes);

				auto repeat = patcher.Patch(*originalContainer, identity, combined);
				CHECK(repeat.has_value() && repeat->Bytes == result->Bytes);
				auto finalized = hashWriter.Write(result->Bytes);
				CHECK(finalized.has_value());
				CHECK(GetU32(result->Bytes, 4) != GetU32(original, 4));
			}
		}
	}

	void Rejection5764Tests()
	{
		const std::filesystem::path root = NANBUSTER_LAMBERT_REFERENCE_ROOT;
		const auto identity = NaNBuster::LambertShaderIdentities[6];
		const auto original = NaNBuster::TestFixtures::LoadBinaryFile((root / identity.ReferenceStem / "original.dxbc").string());
		const auto container = Inspect(original);
		CHECK(container.has_value());
		if (!container) {
			return;
		}
		const NaNBuster::DxbcReflectedLightLogClampPatcher patcher;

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

		auto patched = patcher.Patch(*container, identity);
		CHECK(patched.has_value());
		if (patched) {
			auto patchedContainer = Inspect(patched->Bytes);
			auto patchedIdentity = identity;
			MatchIdentityToBytes(patchedIdentity, patched->Bytes);
			auto already = patcher.Patch(*patchedContainer, patchedIdentity);
			CHECK(!already && already.error().Code == DxbcErrorCode::AlreadyPatched);
		}

		const std::size_t anchor = Find5764Anchor(*container);
		CHECK(anchor != container->Instructions().size());
		if (anchor == container->Instructions().size()) {
			return;
		}
		Bytes malformed = original;
		const auto destinationOffset = container->ShaderStreamFileOffset() +
			(container->Instructions()[anchor].TokenOffset + 1) * 4;
		SetU32(malformed, destinationOffset, 0x00100012u);
		auto malformedContainer = Inspect(malformed);
		auto malformedIdentity = identity;
		MatchIdentityToBytes(malformedIdentity, malformed);
		auto missing = patcher.Patch(*malformedContainer, malformedIdentity);
		CHECK(!missing && missing.error().Code == DxbcErrorCode::TargetRegionMissing);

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
	}

	void RejectionTests()
	{
		const std::filesystem::path root = NANBUSTER_LAMBERT_REFERENCE_ROOT;
		const auto identity = NaNBuster::LambertShaderIdentities[4];
		const auto original = NaNBuster::TestFixtures::LoadBinaryFile((root / identity.ReferenceStem / "original.dxbc").string());
		const auto container = Inspect(original);
		CHECK(container.has_value());
		if (!container) {
			return;
		}
		const NaNBuster::DxbcReflectedLightLogClampPatcher patcher;

		auto wrongSizeIdentity = identity;
		--wrongSizeIdentity.Identity.BytecodeSize;
		auto wrongSize = patcher.Patch(*container, wrongSizeIdentity);
		CHECK(!wrongSize && wrongSize.error().Code == DxbcErrorCode::TargetSizeMismatch);

		Bytes wrongHashBytes = original;
		wrongHashBytes[4] ^= std::byte{ 0xFF };
		auto wrongHashContainer = Inspect(wrongHashBytes);
		CHECK(wrongHashContainer.has_value());
		auto wrongHash = patcher.Patch(*wrongHashContainer, identity);
		CHECK(!wrongHash && wrongHash.error().Code == DxbcErrorCode::HashMismatch);

		auto wrongStageIdentity = identity;
		wrongStageIdentity.Stage = NaNBuster::LambertShaderStage::Compute;
		auto wrongStage = patcher.Patch(*container, wrongStageIdentity);
		CHECK(!wrongStage && wrongStage.error().Code == DxbcErrorCode::TargetRegionMissing);

		const auto otherIdentity = NaNBuster::LambertShaderIdentities[8];
		const auto otherBytes = NaNBuster::TestFixtures::LoadBinaryFile(
			(root / otherIdentity.ReferenceStem / "original.dxbc").string());
		auto otherContainer = Inspect(otherBytes);
		CHECK(otherContainer.has_value());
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
		if (anchor == container->Instructions().size()) {
			CHECK(anchor != container->Instructions().size());
			return;
		}
		Bytes malformed = original;
		const auto& stream = container->ShaderStream();
		const auto destinationOffset = container->ShaderStreamFileOffset() +
			(container->Instructions()[anchor].TokenOffset + 1) * 4;
		SetU32(malformed, destinationOffset, 0x00100012u);
		auto malformedContainer = Inspect(malformed);
		auto malformedIdentity = identity;
		MatchIdentityToBytes(malformedIdentity, malformed);
		auto missing = patcher.Patch(*malformedContainer, malformedIdentity);
		CHECK(!missing && missing.error().Code == DxbcErrorCode::TargetRegionMissing);

		Bytes sequence;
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

		const std::size_t directAnchor = FindDirectAnchor(*container);
		if (directAnchor == container->Instructions().size()) {
			CHECK(directAnchor != container->Instructions().size());
			return;
		}
		Bytes directMalformed = original;
		const auto directDestinationOffset = container->ShaderStreamFileOffset() +
			(container->Instructions()[directAnchor].TokenOffset + 1) * 4;
		SetU32(directMalformed, directDestinationOffset, 0x00100012u);
		auto directMalformedContainer = Inspect(directMalformed);
		auto directMalformedIdentity = identity;
		MatchIdentityToBytes(directMalformedIdentity, directMalformed);
		auto directMissing = patcher.Patch(*directMalformedContainer, directMalformedIdentity);
		CHECK(!directMissing && directMissing.error().Code == DxbcErrorCode::TargetRegionMissing);

		sequence.clear();
		for (std::size_t i = directAnchor; i < directAnchor + 9; ++i) {
			const auto& instruction = container->Instructions()[i];
			for (std::size_t token = 0; token < instruction.TokenLength; ++token) {
				const std::size_t offset = (instruction.TokenOffset + token) * 4;
				for (std::size_t byte = 0; byte < 4; ++byte) {
					sequence.push_back(stream[offset + byte]);
				}
			}
		}
		auto ambiguousDirect = InsertRawTokens(original, container->Instructions()[directAnchor + 9].TokenOffset, sequence);
		auto ambiguousDirectContainer = Inspect(ambiguousDirect);
		auto ambiguousDirectIdentity = identity;
		MatchIdentityToBytes(ambiguousDirectIdentity, ambiguousDirect);
		auto duplicateDirect = patcher.Patch(*ambiguousDirectContainer, ambiguousDirectIdentity);
		CHECK(!duplicateDirect && duplicateDirect.error().Code == DxbcErrorCode::TargetRegionMissing);
	}
}

auto main() -> int
{
	RealTargetTests();
	Real5764TargetTests();
	RejectionTests();
	Rejection5764Tests();
	if (g_failures != 0) {
		std::cerr << "Core.DxbcReflectedLightLogClampPatcher: " << g_failures << " check(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Core.DxbcReflectedLightLogClampPatcher: all checks passed (OG/AE 5641/5764, clamp-only/combined, "
				 "tokens, remainder, rejection, determinism).\n";
	return EXIT_SUCCESS;
}
