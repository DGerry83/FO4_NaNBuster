#include "Core/DxbcDirectLightLogClampPatcher.h"

#include "Core/DxbcAnisotropicSpecularClampPatcher.h"
#include "Core/DxbcInspector.h"
#include "Core/DxbcLambertGuardPatcher.h"
#include "Core/ShaderIdentityMatcher.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace NaNBuster
{
	namespace
	{
		constexpr std::size_t kHashOffset = 4;
		constexpr std::size_t kDeclaredTotalOffset = 24;
		constexpr std::size_t kChunkTableOffset = 32;
		constexpr std::size_t kChunkHeaderSize = 8;

		constexpr std::uint32_t kShexFourCC = 0x58454853u;
		constexpr std::uint32_t kShdrFourCC = 0x52444853u;
		constexpr std::uint32_t kPixelShader50 = 0x00000050u;

		constexpr std::uint32_t kOpcodeDp3 = 16;
		constexpr std::uint32_t kOpcodeDp4 = 17;
		constexpr std::uint32_t kOpcodeExp = 25;
		constexpr std::uint32_t kOpcodeLog = 47;
		constexpr std::uint32_t kOpcodeMax = 52;
		constexpr std::uint32_t kOpcodeMul = 56;
		constexpr std::uint32_t kOpcodeDclTemps = 104;

		constexpr std::uint32_t kFloatZero = 0;
		constexpr std::uint32_t kFloatTwoPointTwo = 0x400CCCCDu;
		constexpr std::uint32_t kImmediate32ScalarOperand = 0x00004001u;
		constexpr std::uint32_t kMaxScalarInstructionToken = 0x07000034u;
		constexpr std::uint32_t kR0XDestination = 0x00100012u;
		constexpr std::uint32_t kR0YDestination = 0x00100022u;
		constexpr std::uint32_t kR0ZDestination = 0x00100042u;
		constexpr std::uint32_t kR0WDestination = 0x00100082u;
		constexpr std::uint32_t kR0XyzDestination = 0x00100072u;
		constexpr std::uint32_t kR0XSource = 0x0010000Au;
		constexpr std::uint32_t kR0ZSource = 0x0010002Au;
		constexpr std::uint32_t kR0WSource = 0x0010003Au;
		constexpr std::uint32_t kR3XyzwSource = 0x00100E46u;

		constexpr std::size_t kDirectInsertedTokenCount = 21;
		constexpr std::size_t kDirectInsertedByteCount = kDirectInsertedTokenCount * sizeof(std::uint32_t);
		constexpr std::array<std::uint32_t, kDirectInsertedTokenCount> kFirstClampTokens{
			kMaxScalarInstructionToken, kR0ZDestination, 0, kR0ZSource, 0, kImmediate32ScalarOperand, kFloatZero,
			kMaxScalarInstructionToken, kR0WDestination, 0, kR0WSource, 0, kImmediate32ScalarOperand, kFloatZero,
			kMaxScalarInstructionToken, kR0WDestination, 5, kR0WSource, 5, kImmediate32ScalarOperand, kFloatZero,
		};
		constexpr std::array<std::uint32_t, kDirectInsertedTokenCount> kSecondClampTokens{
			kMaxScalarInstructionToken, kR0WDestination, 9, kR0WSource, 9, kImmediate32ScalarOperand, kFloatZero,
			kMaxScalarInstructionToken, kR0XDestination, 11, kR0XSource, 11, kImmediate32ScalarOperand, kFloatZero,
			kMaxScalarInstructionToken, kR0XDestination, 10, kR0XSource, 10, kImmediate32ScalarOperand, kFloatZero,
		};

		auto ReadU32(const std::byte* p) noexcept -> std::uint32_t
		{
			return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(p[0])) |
				(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(p[1])) << 8) |
				(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(p[2])) << 16) |
				(static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(p[3])) << 24);
		}

		void WriteU32(std::byte* p, std::uint32_t value) noexcept
		{
			for (unsigned i = 0; i < 4; ++i) {
				p[i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
			}
		}

		auto TokenAt(ByteView stream, std::size_t offset) noexcept -> std::uint32_t
		{
			return ReadU32(stream.data() + offset * sizeof(std::uint32_t));
		}

		auto FindShaderChunk(const DxbcContainerView& container) -> const DxbcChunkDescriptor*
		{
			for (const auto& chunk : container.Chunks()) {
				if (chunk.FourCC == kShexFourCC || chunk.FourCC == kShdrFourCC) {
					return &chunk;
				}
			}
			return nullptr;
		}

		bool ContainsToken(ByteView stream, const DxbcInstructionDescriptor& instruction, std::uint32_t value) noexcept
		{
			for (std::size_t i = 0; i < instruction.TokenLength; ++i) {
				if (TokenAt(stream, instruction.TokenOffset + i) == value) {
					return true;
				}
			}
			return false;
		}

		bool IsDp4(
			ByteView stream,
			const DxbcInstructionDescriptor& instruction,
			std::uint32_t destination,
			std::uint32_t destinationRegister,
			std::uint32_t lightIndex,
			std::uint32_t normalRegister) noexcept
		{
			return instruction.Opcode == kOpcodeDp4 && instruction.TokenLength == 8 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == destinationRegister &&
				TokenAt(stream, instruction.TokenOffset + 4) == 2 &&
				TokenAt(stream, instruction.TokenOffset + 5) == lightIndex &&
				TokenAt(stream, instruction.TokenOffset + 6) == kR3XyzwSource &&
				TokenAt(stream, instruction.TokenOffset + 7) == normalRegister;
		}

		bool IsLog(
			ByteView stream,
			const DxbcInstructionDescriptor& instruction,
			std::uint32_t destination,
			std::uint32_t destinationRegister,
			std::uint32_t source,
			std::uint32_t sourceRegister) noexcept
		{
			return instruction.Opcode == kOpcodeLog && instruction.TokenLength == 5 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == destinationRegister &&
				TokenAt(stream, instruction.TokenOffset + 3) == source &&
				TokenAt(stream, instruction.TokenOffset + 4) == sourceRegister;
		}

		enum class DirectClampSequence
		{
			First,
			Second,
		};

		struct DirectClampAnchor
		{
			std::size_t InsertionTokenOffset;
			DirectClampSequence Sequence;
		};

		auto FindDirectClampAnchor(const DxbcContainerView& container) -> std::optional<DirectClampAnchor>
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			std::optional<DirectClampAnchor> result;
			for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
				if (!IsDp4(stream, instructions[i], kR0ZDestination, 0, 6, 5) ||
					!IsDp4(stream, instructions[i + 1], kR0WDestination, 0, 7, 5) ||
					!IsDp4(stream, instructions[i + 2], kR0WDestination, 5, 8, 5) ||
					!IsLog(stream, instructions[i + 3], 0x00100012u, 6, kR0ZSource, 0) ||
					!IsLog(stream, instructions[i + 4], 0x00100022u, 6, kR0WSource, 0) ||
					!IsLog(stream, instructions[i + 5], kR0ZDestination, 6, kR0WSource, 5) ||
					instructions[i + 6].Opcode != kOpcodeMul || instructions[i + 7].Opcode != kOpcodeExp ||
					instructions[i + 8].Opcode != kOpcodeDp3 ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 2) != 6 ||
					!ContainsToken(stream, instructions[i + 6], kFloatTwoPointTwo) ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 2) != 6) {
					continue;
				}
				if (result) {
					return std::nullopt;
				}
				result = DirectClampAnchor{ instructions[i + 3].TokenOffset, DirectClampSequence::First };
			}
			return result;
		}

		auto FindSecondDirectClampAnchor(const DxbcContainerView& container) -> std::optional<DirectClampAnchor>
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			std::optional<DirectClampAnchor> result;
			for (std::size_t i = 0; i + 9 < instructions.size(); ++i) {
				if (!IsDp4(stream, instructions[i], kR0WDestination, 9, 6, 10) ||
					!IsDp4(stream, instructions[i + 1], kR0XDestination, 11, 7, 10) ||
					!IsDp4(stream, instructions[i + 2], kR0XDestination, 10, 8, 10) ||
					!IsLog(stream, instructions[i + 3], kR0XDestination, 12, kR0WSource, 9) ||
					!IsLog(stream, instructions[i + 4], kR0YDestination, 12, kR0XSource, 11) ||
					!IsLog(stream, instructions[i + 5], kR0ZDestination, 12, kR0XSource, 10) ||
					instructions[i + 6].Opcode != kOpcodeMul || instructions[i + 7].Opcode != kOpcodeExp ||
					instructions[i + 8].Opcode != kOpcodeMul || instructions[i + 9].Opcode != kOpcodeMul ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 2) != 10 ||
					!ContainsToken(stream, instructions[i + 6], kFloatTwoPointTwo) ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 2) != 10 ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 2) != 10 ||
					TokenAt(stream, instructions[i + 9].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 9].TokenOffset + 2) != 9) {
					continue;
				}
				if (result) {
					return std::nullopt;
				}
				result = DirectClampAnchor{ instructions[i + 3].TokenOffset, DirectClampSequence::Second };
			}
			return result;
		}

		bool IsDirectMax(
			ByteView stream,
			const DxbcInstructionDescriptor& instruction,
			std::uint32_t destination,
			std::uint32_t destinationRegister,
			std::uint32_t source,
			std::uint32_t sourceRegister) noexcept
		{
			return instruction.Opcode == kOpcodeMax && instruction.TokenLength == 7 &&
				TokenAt(stream, instruction.TokenOffset) == kMaxScalarInstructionToken &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == destinationRegister &&
				TokenAt(stream, instruction.TokenOffset + 3) == source &&
				TokenAt(stream, instruction.TokenOffset + 4) == sourceRegister &&
				TokenAt(stream, instruction.TokenOffset + 5) == kImmediate32ScalarOperand &&
				TokenAt(stream, instruction.TokenOffset + 6) == kFloatZero;
		}

		bool HasDirectClamp(const DxbcContainerView& container) noexcept
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			for (std::size_t i = 0; i + 2 < instructions.size(); ++i) {
				if (IsDirectMax(stream, instructions[i], kR0ZDestination, 0, kR0ZSource, 0) &&
					IsDirectMax(stream, instructions[i + 1], kR0WDestination, 0, kR0WSource, 0) &&
					IsDirectMax(stream, instructions[i + 2], kR0WDestination, 5, kR0WSource, 5)) {
					return true;
				}
			}
			return false;
		}

		bool HasSecondDirectClamp(const DxbcContainerView& container) noexcept
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			for (std::size_t i = 0; i + 2 < instructions.size(); ++i) {
				if (IsDirectMax(stream, instructions[i], kR0WDestination, 9, kR0WSource, 9) &&
					IsDirectMax(stream, instructions[i + 1], kR0XDestination, 11, kR0XSource, 11) &&
					IsDirectMax(stream, instructions[i + 2], kR0XDestination, 10, kR0XSource, 10)) {
					return true;
				}
			}
			return false;
		}

		struct TempsDeclaration
		{
			std::size_t TokenOffset;
			std::uint32_t Count;
		};

		auto FindTemps(const DxbcContainerView& container) -> std::optional<TempsDeclaration>
		{
			std::optional<TempsDeclaration> result;
			for (const auto& instruction : container.Instructions()) {
				if (instruction.Opcode != kOpcodeDclTemps) {
					continue;
				}
				if (result || instruction.TokenLength != 2) {
					return std::nullopt;
				}
				result = TempsDeclaration{
					instruction.TokenOffset,
					TokenAt(container.ShaderStream(), instruction.TokenOffset + 1),
				};
			}
			return result;
		}

		auto InsertDirectClamp(const DxbcContainerView& container, const DirectClampAnchor& anchor)
			-> std::expected<std::vector<std::byte>, DxbcError>
		{
			const ByteView original = container.OriginalBytes();
			const auto* shaderChunk = FindShaderChunk(container);
			if (shaderChunk == nullptr ||
				original.size() > std::numeric_limits<std::uint32_t>::max() - kDirectInsertedByteCount) {
				return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, anchor.InsertionTokenOffset });
			}

			const std::size_t newTotal = original.size() + kDirectInsertedByteCount;
			const std::size_t insertionFileOffset =
				container.ShaderStreamFileOffset() + anchor.InsertionTokenOffset * sizeof(std::uint32_t);
			const auto& tokens = anchor.Sequence == DirectClampSequence::First ? kFirstClampTokens : kSecondClampTokens;

			std::vector<std::byte> corrected;
			corrected.reserve(newTotal);
			corrected.insert(corrected.end(), original.begin(), original.begin() + insertionFileOffset);
			for (const std::uint32_t token : tokens) {
				const std::size_t at = corrected.size();
				corrected.resize(at + sizeof(std::uint32_t));
				WriteU32(corrected.data() + at, token);
			}
			corrected.insert(corrected.end(), original.begin() + insertionFileOffset, original.end());

			WriteU32(corrected.data() + kDeclaredTotalOffset, static_cast<std::uint32_t>(newTotal));
			for (std::size_t i = 0; i < container.Chunks().size(); ++i) {
				const auto& chunk = container.Chunks()[i];
				if (chunk.Offset > shaderChunk->Offset) {
					const std::size_t entry = kChunkTableOffset + i * sizeof(std::uint32_t);
					WriteU32(corrected.data() + entry,
						static_cast<std::uint32_t>(ReadU32(corrected.data() + entry) + kDirectInsertedByteCount));
				}
			}
			WriteU32(corrected.data() + shaderChunk->Offset + 4,
				static_cast<std::uint32_t>(shaderChunk->Size + kDirectInsertedByteCount));
			WriteU32(corrected.data() + shaderChunk->Offset + kChunkHeaderSize + sizeof(std::uint32_t),
				static_cast<std::uint32_t>(container.ShaderTokenCount() + 2 + kDirectInsertedTokenCount));
			return corrected;
		}
	}

	auto DxbcDirectLightLogClampPatcher::Patch(
		const DxbcContainerView& container,
		const LambertShaderIdentity& identity,
		bool includeLambertGuard,
		bool includeAnisotropicClamp) const
		-> std::expected<DxbcDirectLightLogClampPatchResult, DxbcError>
	try
	{
		const ByteView original = container.OriginalBytes();
		if (identity.ReferenceStem != LambertShaderIdentities[9].ReferenceStem) {
			return std::unexpected(DxbcError{ DxbcErrorCode::HashMismatch, kHashOffset });
		}
		if (original.size() != identity.Identity.BytecodeSize) {
			return std::unexpected(DxbcError{ DxbcErrorCode::TargetSizeMismatch, kDeclaredTotalOffset });
		}
		if (!ShaderIdentityMatcher::Matches(original, identity.Identity)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::HashMismatch, kHashOffset });
		}

		const auto* shaderChunk = FindShaderChunk(container);
		if (shaderChunk == nullptr) {
			return std::unexpected(DxbcError{ DxbcErrorCode::MissingShaderChunk, 0 });
		}
		if (identity.Stage != LambertShaderStage::Pixel ||
			ReadU32(original.data() + shaderChunk->Offset + kChunkHeaderSize) != kPixelShader50) {
			return std::unexpected(DxbcError{ DxbcErrorCode::TargetRegionMissing, shaderChunk->Offset });
		}
		if (HasDirectClamp(container) || HasSecondDirectClamp(container)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::AlreadyPatched, 0 });
		}
		const auto originalTemps = FindTemps(container);
		const auto originalFirstAnchor = FindDirectClampAnchor(container);
		const auto originalSecondAnchor = FindSecondDirectClampAnchor(container);
		if (!originalTemps || !originalFirstAnchor || !originalSecondAnchor) {
			return std::unexpected(DxbcError{ DxbcErrorCode::TargetRegionMissing, 0 });
		}

		std::vector<std::byte> composed;
		std::optional<DxbcContainerView> composedContainerStorage;
		const DxbcContainerView* baseContainer = &container;
		if (includeAnisotropicClamp) {
			auto anisotropicIdentity = identity;
			anisotropicIdentity.Identity.ShaderUid = LambertShaderIdentities[9].Identity.ShaderUid;
			auto patched = DxbcAnisotropicSpecularClampPatcher{}.Patch(container, anisotropicIdentity, includeLambertGuard);
			if (!patched) {
				return std::unexpected(patched.error());
			}
			composed = std::move(patched->Bytes);
		}
		else if (includeLambertGuard) {
			auto patched = DxbcLambertGuardPatcher{}.Patch(container, identity);
			if (!patched) {
				return std::unexpected(patched.error());
			}
			composed = std::move(patched->Bytes);
		}
		if (includeAnisotropicClamp || includeLambertGuard) {
			auto inspected = DxbcInspector{}.Inspect(ByteView{ composed.data(), composed.size() });
			if (!inspected) {
				return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, inspected.error().Offset });
			}
			composedContainerStorage = std::move(*inspected);
			baseContainer = &*composedContainerStorage;
		}

		const auto firstAnchor = FindDirectClampAnchor(*baseContainer);
		const auto secondAnchor = FindSecondDirectClampAnchor(*baseContainer);
		const auto baseTemps = FindTemps(*baseContainer);
		if (!firstAnchor || !secondAnchor || !baseTemps ||
			baseTemps->Count != originalTemps->Count + (includeLambertGuard ? 2u : 0u) ||
			baseContainer->Instructions().size() != container.Instructions().size() +
				(includeLambertGuard ? 6u : 0u) + (includeAnisotropicClamp ? 1u : 0u)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, 0 });
		}
		auto withFirstClamp = InsertDirectClamp(*baseContainer, *firstAnchor);
		if (!withFirstClamp) {
			return std::unexpected(withFirstClamp.error());
		}
		auto intermediate = DxbcInspector{}.Inspect(ByteView{ withFirstClamp->data(), withFirstClamp->size() });
		if (!intermediate) {
			return std::unexpected(intermediate.error());
		}
		const auto intermediateSecondAnchor = FindSecondDirectClampAnchor(*intermediate);
		if (!intermediateSecondAnchor) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, secondAnchor->InsertionTokenOffset });
		}
		auto corrected = InsertDirectClamp(*intermediate, *intermediateSecondAnchor);
		if (!corrected) {
			return std::unexpected(corrected.error());
		}

		auto recheck = DxbcInspector{}.Inspect(ByteView{ corrected->data(), corrected->size() });
		if (!recheck) {
			return std::unexpected(recheck.error());
		}
		const auto newTemps = FindTemps(*recheck);
		const std::size_t insertedTokenCount = 2 * kDirectInsertedTokenCount + (includeLambertGuard ? 42u : 0u) +
			(includeAnisotropicClamp ? 7u : 0u);
		if (recheck->Instructions().size() != baseContainer->Instructions().size() + 6 ||
			recheck->ShaderTokenCount() != baseContainer->ShaderTokenCount() + 2 * kDirectInsertedTokenCount ||
			!newTemps || newTemps->Count != baseTemps->Count ||
			!HasDirectClamp(*recheck) || !HasSecondDirectClamp(*recheck)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, firstAnchor->InsertionTokenOffset });
		}

		return DxbcDirectLightLogClampPatchResult{
			.Bytes = std::move(*corrected),
			.InsertionTokenOffset = firstAnchor->InsertionTokenOffset,
			.InsertionFileOffset = baseContainer->ShaderStreamFileOffset() + firstAnchor->InsertionTokenOffset * sizeof(std::uint32_t),
			.InsertedTokenCount = insertedTokenCount,
			.OriginalTempCount = originalTemps->Count,
			.IncludesLambertGuard = includeLambertGuard,
			.IncludesAnisotropicClamp = includeAnisotropicClamp,
		};
	}
	catch (...) {
		return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, 0 });
	}
}
