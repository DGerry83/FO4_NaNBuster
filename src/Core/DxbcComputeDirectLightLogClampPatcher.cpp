#include "Core/DxbcComputeDirectLightLogClampPatcher.h"

#include "Core/ComputeDirectLightShaderIdentity.h"
#include "Core/DxbcInspector.h"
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
		constexpr std::uint32_t kComputeShader50 = 0x00050050u;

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
		constexpr std::uint32_t kR2WDestination = 0x00100082u;
		constexpr std::uint32_t kR3ZDestination = 0x00100042u;
		constexpr std::uint32_t kR3WDestination = 0x00100082u;
		constexpr std::uint32_t kR2WSource = 0x0010003Au;
		constexpr std::uint32_t kR3ZSource = 0x0010002Au;
		constexpr std::uint32_t kR3WSource = 0x0010003Au;
		constexpr std::uint32_t kR7XyzwSource = 0x00100E46u;
		constexpr std::uint32_t kR13XDestination = 0x00100012u;
		constexpr std::uint32_t kR13YDestination = 0x00100022u;
		constexpr std::uint32_t kR13ZDestination = 0x00100042u;
		constexpr std::uint32_t kR13XyzDestination = 0x00100072u;

		constexpr std::size_t kInsertedTokenCount = 21;
		constexpr std::size_t kInsertedByteCount = kInsertedTokenCount * sizeof(std::uint32_t);
		constexpr std::array<std::uint32_t, kInsertedTokenCount> kInsertedTokens{
			kMaxScalarInstructionToken, kR2WDestination, 2, kR2WSource, 2, kImmediate32ScalarOperand, kFloatZero,
			kMaxScalarInstructionToken, kR3ZDestination, 3, kR3ZSource, 3, kImmediate32ScalarOperand, kFloatZero,
			kMaxScalarInstructionToken, kR3WDestination, 3, kR3WSource, 3, kImmediate32ScalarOperand, kFloatZero,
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
			std::uint32_t lightIndex) noexcept
		{
			return instruction.Opcode == kOpcodeDp4 && instruction.TokenLength == 8 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == destinationRegister &&
				TokenAt(stream, instruction.TokenOffset + 4) == 0 &&
				TokenAt(stream, instruction.TokenOffset + 5) == lightIndex &&
				TokenAt(stream, instruction.TokenOffset + 6) == kR7XyzwSource &&
				TokenAt(stream, instruction.TokenOffset + 7) == 7;
		}

		bool IsLog(
			ByteView stream,
			const DxbcInstructionDescriptor& instruction,
			std::uint32_t destination,
			std::uint32_t source,
			std::uint32_t sourceRegister) noexcept
		{
			return instruction.Opcode == kOpcodeLog && instruction.TokenLength == 5 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == 13 &&
				TokenAt(stream, instruction.TokenOffset + 3) == source &&
				TokenAt(stream, instruction.TokenOffset + 4) == sourceRegister;
		}

		bool IsMax(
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

		bool HasClamp(const DxbcContainerView& container) noexcept
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			for (std::size_t i = 0; i + 2 < instructions.size(); ++i) {
				if (IsMax(stream, instructions[i], kR2WDestination, 2, kR2WSource, 2) &&
					IsMax(stream, instructions[i + 1], kR3ZDestination, 3, kR3ZSource, 3) &&
					IsMax(stream, instructions[i + 2], kR3WDestination, 3, kR3WSource, 3)) {
					return true;
				}
			}
			return false;
		}

		auto FindClampAnchor(const DxbcContainerView& container) -> std::optional<std::size_t>
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			std::optional<std::size_t> result;
			for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
				if (!IsDp4(stream, instructions[i], kR2WDestination, 2, 4) ||
					!IsDp4(stream, instructions[i + 1], kR3ZDestination, 3, 5) ||
					!IsDp4(stream, instructions[i + 2], kR3WDestination, 3, 6) ||
					!IsLog(stream, instructions[i + 3], kR13XDestination, kR2WSource, 2) ||
					!IsLog(stream, instructions[i + 4], kR13YDestination, kR3ZSource, 3) ||
					!IsLog(stream, instructions[i + 5], kR13ZDestination, kR3WSource, 3) ||
					instructions[i + 6].Opcode != kOpcodeMul || instructions[i + 7].Opcode != kOpcodeExp ||
					instructions[i + 8].Opcode != kOpcodeDp3 ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 1) != kR13XyzDestination ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 2) != 13 ||
					!ContainsToken(stream, instructions[i + 6], kFloatTwoPointTwo) ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 1) != kR13XyzDestination ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 2) != 13 ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 1) != kR2WDestination ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 2) != 2) {
					continue;
				}
				if (result) {
					return std::nullopt;
				}
				result = instructions[i + 3].TokenOffset;
			}
			return result;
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

		auto InsertClamp(const DxbcContainerView& container, std::size_t insertionTokenOffset)
			-> std::expected<std::vector<std::byte>, DxbcError>
		{
			const ByteView original = container.OriginalBytes();
			const auto* shaderChunk = FindShaderChunk(container);
			if (shaderChunk == nullptr ||
				original.size() > std::numeric_limits<std::uint32_t>::max() - kInsertedByteCount) {
				return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, insertionTokenOffset });
			}

			const std::size_t newTotal = original.size() + kInsertedByteCount;
			const std::size_t insertionFileOffset =
				container.ShaderStreamFileOffset() + insertionTokenOffset * sizeof(std::uint32_t);
			std::vector<std::byte> corrected;
			corrected.reserve(newTotal);
			corrected.insert(corrected.end(), original.begin(), original.begin() + insertionFileOffset);
			for (const std::uint32_t token : kInsertedTokens) {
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
						static_cast<std::uint32_t>(ReadU32(corrected.data() + entry) + kInsertedByteCount));
				}
			}
			WriteU32(corrected.data() + shaderChunk->Offset + 4,
				static_cast<std::uint32_t>(shaderChunk->Size + kInsertedByteCount));
			WriteU32(corrected.data() + shaderChunk->Offset + kChunkHeaderSize + sizeof(std::uint32_t),
				static_cast<std::uint32_t>(container.ShaderTokenCount() + 2 + kInsertedTokenCount));
			return corrected;
		}
	}

	auto DxbcComputeDirectLightLogClampPatcher::Patch(const DxbcContainerView& container) const
		-> std::expected<DxbcComputeDirectLightLogClampPatchResult, DxbcError>
	try
	{
		if (HasClamp(container)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::AlreadyPatched, 0 });
		}
		const ByteView original = container.OriginalBytes();
		if (original.size() != ComputeDirectLightTargetIdentity.BytecodeSize) {
			return std::unexpected(DxbcError{ DxbcErrorCode::TargetSizeMismatch, kDeclaredTotalOffset });
		}
		if (!ShaderIdentityMatcher::Matches(original, ComputeDirectLightTargetIdentity)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::HashMismatch, kHashOffset });
		}

		const auto* shaderChunk = FindShaderChunk(container);
		if (shaderChunk == nullptr) {
			return std::unexpected(DxbcError{ DxbcErrorCode::MissingShaderChunk, 0 });
		}
		if (ReadU32(original.data() + shaderChunk->Offset + kChunkHeaderSize) != kComputeShader50) {
			return std::unexpected(DxbcError{ DxbcErrorCode::TargetRegionMissing, shaderChunk->Offset });
		}
		const auto originalTemps = FindTemps(container);
		const auto anchor = FindClampAnchor(container);
		if (!originalTemps || originalTemps->Count != 24 || !anchor) {
			return std::unexpected(DxbcError{ DxbcErrorCode::TargetRegionMissing, 0 });
		}

		auto corrected = InsertClamp(container, *anchor);
		if (!corrected) {
			return std::unexpected(corrected.error());
		}
		auto recheck = DxbcInspector{}.Inspect(ByteView{ corrected->data(), corrected->size() });
		if (!recheck) {
			return std::unexpected(recheck.error());
		}
		const auto newTemps = FindTemps(*recheck);
		if (recheck->Instructions().size() != container.Instructions().size() + 3 ||
			recheck->ShaderTokenCount() != container.ShaderTokenCount() + kInsertedTokenCount ||
			!newTemps || newTemps->Count != originalTemps->Count || !HasClamp(*recheck)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, *anchor });
		}

		return DxbcComputeDirectLightLogClampPatchResult{
			.Bytes = std::move(*corrected),
			.InsertionTokenOffset = *anchor,
			.InsertionFileOffset = container.ShaderStreamFileOffset() + *anchor * sizeof(std::uint32_t),
			.InsertedTokenCount = kInsertedTokenCount,
			.OriginalTempCount = originalTemps->Count,
		};
	}
	catch (...) {
		return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, 0 });
	}
}
