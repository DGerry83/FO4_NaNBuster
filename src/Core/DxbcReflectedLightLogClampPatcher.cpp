#include "Core/DxbcReflectedLightLogClampPatcher.h"

#include "Core/DxbcInspector.h"
#include "Core/DxbcLambertGuardPatcher.h"
#include "Core/ShaderIdentityMatcher.h"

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
		constexpr std::uint32_t kOpcodeMad = 50;
		constexpr std::uint32_t kOpcodeLog = 47;
		constexpr std::uint32_t kOpcodeMax = 52;
		constexpr std::uint32_t kOpcodeMul = 56;
		constexpr std::uint32_t kOpcodeDclTemps = 104;

		constexpr std::uint32_t kFloatZero = 0;
		constexpr std::uint32_t kFloatTwoPointTwo = 0x400CCCCDu;
		constexpr std::uint32_t kImmediate32ScalarOperand = 0x00004001u;
		constexpr std::uint32_t kImmediate32VectorOperand = 0x00004002u;
		constexpr std::uint32_t kMaxInstructionToken = 0x0A000034u;
		constexpr std::uint32_t kMaxScalarInstructionToken = 0x07000034u;
		constexpr std::uint32_t kR0YDestination = 0x00100022u;
		constexpr std::uint32_t kR0ZDestination = 0x00100042u;
		constexpr std::uint32_t kR0WDestination = 0x00100082u;
		constexpr std::uint32_t kR0XyzDestination = 0x00100072u;
		constexpr std::uint32_t kR0YzwDestination = 0x001000E2u;
		constexpr std::uint32_t kR0YSource = 0x0010001Au;
		constexpr std::uint32_t kR0ZSource = 0x0010002Au;
		constexpr std::uint32_t kR0WSource = 0x0010003Au;
		constexpr std::uint32_t kR0YzwySource = 0x00100796u;
		constexpr std::uint32_t kR0YyzwSource = 0x00100E56u;
		constexpr std::uint32_t kR2XyzwSource = 0x00100E46u;
		constexpr std::uint32_t kR3XyzwSource = 0x00100E46u;

		constexpr std::size_t kInsertedTokenCount = 10;
		constexpr std::size_t kInsertedByteCount = kInsertedTokenCount * sizeof(std::uint32_t);
		constexpr std::size_t kDirectInsertedTokenCount = 21;
		constexpr std::size_t kDirectInsertedByteCount = kDirectInsertedTokenCount * sizeof(std::uint32_t);
		constexpr std::size_t kTotalInsertedTokenCount = kInsertedTokenCount + kDirectInsertedTokenCount;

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
			std::uint32_t lightIndex) noexcept
		{
			return instruction.Opcode == kOpcodeDp4 && instruction.TokenLength == 8 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == 0 &&
				TokenAt(stream, instruction.TokenOffset + 4) == 2 &&
				TokenAt(stream, instruction.TokenOffset + 5) == lightIndex &&
				TokenAt(stream, instruction.TokenOffset + 6) == kR3XyzwSource &&
				TokenAt(stream, instruction.TokenOffset + 7) == 3;
		}

		bool IsLog(
			ByteView stream,
			const DxbcInstructionDescriptor& instruction,
			std::uint32_t destination,
			std::uint32_t source) noexcept
		{
			return instruction.Opcode == kOpcodeLog && instruction.TokenLength == 5 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == 3 &&
				TokenAt(stream, instruction.TokenOffset + 3) == source &&
				TokenAt(stream, instruction.TokenOffset + 4) == 0;
		}

		bool Is5764Dp4(
			ByteView stream,
			const DxbcInstructionDescriptor& instruction,
			std::uint32_t destination,
			std::uint32_t lightIndex) noexcept
		{
			return instruction.Opcode == kOpcodeDp4 && instruction.TokenLength == 8 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == 0 &&
				TokenAt(stream, instruction.TokenOffset + 4) == 2 &&
				TokenAt(stream, instruction.TokenOffset + 5) == lightIndex &&
				TokenAt(stream, instruction.TokenOffset + 6) == kR2XyzwSource &&
				TokenAt(stream, instruction.TokenOffset + 7) == 2;
		}

		bool IsDirectDp4(
			ByteView stream,
			const DxbcInstructionDescriptor& instruction,
			std::uint32_t destination,
			std::uint32_t destinationRegister,
			std::uint32_t lightIndex) noexcept
		{
			return instruction.Opcode == kOpcodeDp4 && instruction.TokenLength == 8 &&
				TokenAt(stream, instruction.TokenOffset + 1) == destination &&
				TokenAt(stream, instruction.TokenOffset + 2) == destinationRegister &&
				TokenAt(stream, instruction.TokenOffset + 4) == 2 &&
				TokenAt(stream, instruction.TokenOffset + 5) == lightIndex &&
				TokenAt(stream, instruction.TokenOffset + 6) == kR3XyzwSource &&
				TokenAt(stream, instruction.TokenOffset + 7) == 3;
		}

		bool IsDirectLog(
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

		struct DirectClampAnchor
		{
			std::size_t InsertionTokenOffset;
		};

		auto FindDirectClampAnchor(const DxbcContainerView& container) -> std::optional<DirectClampAnchor>
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			std::optional<DirectClampAnchor> result;
			for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
				if (!IsDirectDp4(stream, instructions[i], kR0WDestination, 0, 6) ||
					!IsDirectDp4(stream, instructions[i + 1], 0x00100012u, 1, 7) ||
					!IsDirectDp4(stream, instructions[i + 2], kR0YDestination, 1, 8) ||
					!IsDirectLog(stream, instructions[i + 3], 0x00100012u, 4, kR0WSource, 0) ||
					!IsDirectLog(stream, instructions[i + 4], kR0YDestination, 4, 0x0010000Au, 1) ||
					!IsDirectLog(stream, instructions[i + 5], kR0ZDestination, 4, kR0YSource, 1) ||
					instructions[i + 6].Opcode != kOpcodeMul || instructions[i + 7].Opcode != kOpcodeExp ||
					instructions[i + 8].Opcode != kOpcodeDp3 ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 2) != 1 ||
					!ContainsToken(stream, instructions[i + 6], kFloatTwoPointTwo) ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 2) != 1) {
					continue;
				}
				if (result) {
					return std::nullopt;
				}
				result = DirectClampAnchor{ instructions[i + 3].TokenOffset };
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
				if (IsDirectMax(stream, instructions[i], kR0WDestination, 0, kR0WSource, 0) &&
					IsDirectMax(stream, instructions[i + 1], 0x00100012u, 1, 0x0010000Au, 1) &&
					IsDirectMax(stream, instructions[i + 2], kR0YDestination, 1, kR0YSource, 1)) {
					return true;
				}
			}
			return false;
		}

		struct ClampAnchor
		{
			std::size_t InsertionTokenOffset;
		};

		auto FindClampAnchor(const DxbcContainerView& container) -> std::optional<ClampAnchor>
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			std::optional<ClampAnchor> result;
			for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
				if (!IsDp4(stream, instructions[i], kR0YDestination, 6) ||
					!IsDp4(stream, instructions[i + 1], kR0ZDestination, 7) ||
					!IsDp4(stream, instructions[i + 2], kR0WDestination, 8) ||
					!IsLog(stream, instructions[i + 3], 0x00100012u, kR0YSource) ||
					!IsLog(stream, instructions[i + 4], kR0YDestination, kR0ZSource) ||
					!IsLog(stream, instructions[i + 5], kR0ZDestination, kR0WSource) ||
					instructions[i + 6].Opcode != kOpcodeMul || instructions[i + 7].Opcode != kOpcodeExp ||
					instructions[i + 8].Opcode != kOpcodeMul ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 1) != kR0YzwDestination ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 2) != 0 ||
					!ContainsToken(stream, instructions[i + 6], kFloatTwoPointTwo) ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 1) != kR0YzwDestination ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 2) != 0 ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 2) != 0 ||
					!ContainsToken(stream, instructions[i + 8], kR0YzwySource)) {
					continue;
				}
				if (result) {
					return std::nullopt;
				}
				result = ClampAnchor{ instructions[i + 3].TokenOffset };
			}
			return result;
		}

		auto Find5764ClampAnchor(const DxbcContainerView& container) -> std::optional<ClampAnchor>
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			std::optional<ClampAnchor> result;
			for (std::size_t i = 0; i + 8 < instructions.size(); ++i) {
				if (!Is5764Dp4(stream, instructions[i], kR0YDestination, 6) ||
					!Is5764Dp4(stream, instructions[i + 1], kR0ZDestination, 7) ||
					!Is5764Dp4(stream, instructions[i + 2], kR0WDestination, 8) ||
					!IsLog(stream, instructions[i + 3], 0x00100012u, kR0YSource) ||
					!IsLog(stream, instructions[i + 4], kR0YDestination, kR0ZSource) ||
					!IsLog(stream, instructions[i + 5], kR0ZDestination, kR0WSource) ||
					instructions[i + 6].Opcode != kOpcodeMul || instructions[i + 7].Opcode != kOpcodeExp ||
					instructions[i + 8].Opcode != kOpcodeMad ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 1) != kR0YzwDestination ||
					TokenAt(stream, instructions[i + 6].TokenOffset + 2) != 0 ||
					!ContainsToken(stream, instructions[i + 6], kFloatTwoPointTwo) ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 1) != kR0YzwDestination ||
					TokenAt(stream, instructions[i + 7].TokenOffset + 2) != 0 ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 1) != kR0XyzDestination ||
					TokenAt(stream, instructions[i + 8].TokenOffset + 2) != 3) {
					continue;
				}
				if (result) {
					return std::nullopt;
				}
				result = ClampAnchor{ instructions[i + 3].TokenOffset };
			}
			return result;
		}

		bool HasClamp(const DxbcContainerView& container) noexcept
		{
			const auto instructions = container.Instructions();
			const ByteView stream = container.ShaderStream();
			for (std::size_t i = 0; i + 1 < instructions.size(); ++i) {
				const auto& max = instructions[i];
				if (max.Opcode == kOpcodeMax && max.TokenLength == kInsertedTokenCount &&
					instructions[i + 1].Opcode == kOpcodeLog &&
					TokenAt(stream, max.TokenOffset) == kMaxInstructionToken &&
					TokenAt(stream, max.TokenOffset + 1) == kR0YzwDestination &&
					TokenAt(stream, max.TokenOffset + 2) == 0 &&
					TokenAt(stream, max.TokenOffset + 3) == kR0YyzwSource &&
					TokenAt(stream, max.TokenOffset + 4) == 0 &&
					TokenAt(stream, max.TokenOffset + 5) == kImmediate32VectorOperand &&
					TokenAt(stream, max.TokenOffset + 6) == kFloatZero &&
					TokenAt(stream, max.TokenOffset + 7) == kFloatZero &&
					TokenAt(stream, max.TokenOffset + 8) == kFloatZero &&
					TokenAt(stream, max.TokenOffset + 9) == kFloatZero) {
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

		auto InsertClamp(const DxbcContainerView& container, const ClampAnchor& anchor)
			-> std::expected<std::vector<std::byte>, DxbcError>
		{
			const ByteView original = container.OriginalBytes();
			const auto* shaderChunk = FindShaderChunk(container);
			if (shaderChunk == nullptr ||
				original.size() > std::numeric_limits<std::uint32_t>::max() - kInsertedByteCount) {
				return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, anchor.InsertionTokenOffset });
			}

			const std::size_t newTotal = original.size() + kInsertedByteCount;
			const std::size_t insertionFileOffset =
				container.ShaderStreamFileOffset() + anchor.InsertionTokenOffset * sizeof(std::uint32_t);
			const std::vector<std::uint32_t> tokens{
				kMaxInstructionToken,
				kR0YzwDestination,
				0,
				kR0YyzwSource,
				0,
				kImmediate32VectorOperand,
				kFloatZero,
				kFloatZero,
				kFloatZero,
				kFloatZero,
			};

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
						static_cast<std::uint32_t>(ReadU32(corrected.data() + entry) + kInsertedByteCount));
				}
			}
			WriteU32(corrected.data() + shaderChunk->Offset + 4,
				static_cast<std::uint32_t>(shaderChunk->Size + kInsertedByteCount));
			WriteU32(corrected.data() + shaderChunk->Offset + kChunkHeaderSize + sizeof(std::uint32_t),
				static_cast<std::uint32_t>(container.ShaderTokenCount() + 2 + kInsertedTokenCount));
			return corrected;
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
			const std::vector<std::uint32_t> tokens{
				kMaxScalarInstructionToken, kR0WDestination, 0, kR0WSource, 0, kImmediate32ScalarOperand, kFloatZero,
				kMaxScalarInstructionToken, 0x00100012u, 1, 0x0010000Au, 1, kImmediate32ScalarOperand, kFloatZero,
				kMaxScalarInstructionToken, kR0YDestination, 1, kR0YSource, 1, kImmediate32ScalarOperand, kFloatZero,
			};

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

	auto DxbcReflectedLightLogClampPatcher::Patch(
		const DxbcContainerView& container,
		const LambertShaderIdentity& identity,
		bool includeLambertGuard) const
		-> std::expected<DxbcReflectedLightLogClampPatchResult, DxbcError>
	try
	{
		const ByteView original = container.OriginalBytes();
		const bool is5641 = identity.ReferenceStem == LambertShaderIdentities[4].ReferenceStem;
		const bool is5764 = identity.ReferenceStem == LambertShaderIdentities[6].ReferenceStem;
		if (!is5641 && !is5764) {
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
		if (HasClamp(container) || HasDirectClamp(container)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::AlreadyPatched, 0 });
		}
		const auto originalTemps = FindTemps(container);
		const auto originalAnchor = is5764 ? Find5764ClampAnchor(container) : FindClampAnchor(container);
		const auto originalDirectAnchor = is5641 ? FindDirectClampAnchor(container) : std::optional<DirectClampAnchor>{};
		if (!originalTemps || !originalAnchor || (is5641 && !originalDirectAnchor)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::TargetRegionMissing, 0 });
		}

		std::vector<std::byte> guarded;
		std::optional<DxbcContainerView> guardedContainerStorage;
		const DxbcContainerView* baseContainer = &container;
		if (includeLambertGuard) {
			auto guard = DxbcLambertGuardPatcher{}.Patch(container, identity);
			if (!guard) {
				return std::unexpected(guard.error());
			}
			guarded = std::move(guard->Bytes);
			auto inspected = DxbcInspector{}.Inspect(ByteView{ guarded.data(), guarded.size() });
			if (!inspected) {
				return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, inspected.error().Offset });
			}
			guardedContainerStorage = std::move(*inspected);
			baseContainer = &*guardedContainerStorage;
		}

		if (is5764) {
			const auto anchor = Find5764ClampAnchor(*baseContainer);
			const auto baseTemps = FindTemps(*baseContainer);
			if (!anchor || !baseTemps ||
				baseTemps->Count != originalTemps->Count + (includeLambertGuard ? 2u : 0u) ||
				baseContainer->Instructions().size() != container.Instructions().size() + (includeLambertGuard ? 6u : 0u)) {
				return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, 0 });
			}
			auto corrected = InsertClamp(*baseContainer, *anchor);
			if (!corrected) {
				return std::unexpected(corrected.error());
			}
			auto recheck = DxbcInspector{}.Inspect(ByteView{ corrected->data(), corrected->size() });
			if (!recheck) {
				return std::unexpected(recheck.error());
			}
			const auto newTemps = FindTemps(*recheck);

			if (recheck->Instructions().size() != baseContainer->Instructions().size() + 1 ||
				recheck->ShaderTokenCount() != baseContainer->ShaderTokenCount() + kInsertedTokenCount ||
				!newTemps || newTemps->Count != baseTemps->Count || !HasClamp(*recheck)) {
				return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, anchor->InsertionTokenOffset });
			}
			return DxbcReflectedLightLogClampPatchResult{
				.Bytes = std::move(*corrected),
				.InsertionTokenOffset = anchor->InsertionTokenOffset,
				.InsertionFileOffset = baseContainer->ShaderStreamFileOffset() + anchor->InsertionTokenOffset * sizeof(std::uint32_t),
				.InsertedTokenCount = kInsertedTokenCount + (includeLambertGuard ? 42u : 0u),
				.DirectInsertionTokenOffset = 0,
				.DirectInsertionFileOffset = 0,
				.DirectInsertedTokenCount = 0,
				.OriginalTempCount = originalTemps->Count,
				.IncludesLambertGuard = includeLambertGuard,
			};
		}

		const auto directAnchor = FindDirectClampAnchor(*baseContainer);
		const auto baseTemps = FindTemps(*baseContainer);
		if (!directAnchor || !baseTemps ||
			baseTemps->Count != originalTemps->Count + (includeLambertGuard ? 2u : 0u) ||
			baseContainer->Instructions().size() != container.Instructions().size() + (includeLambertGuard ? 6u : 0u)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, 0 });
		}
		auto directCorrected = InsertDirectClamp(*baseContainer, *directAnchor);
		if (!directCorrected) {
			return std::unexpected(directCorrected.error());
		}
		auto directContainer = DxbcInspector{}.Inspect(ByteView{ directCorrected->data(), directCorrected->size() });
		if (!directContainer) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, directContainer.error().Offset });
		}
		const auto anchor = FindClampAnchor(*directContainer);
		if (!anchor) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, 0 });
		}
		auto corrected = InsertClamp(*directContainer, *anchor);
		if (!corrected) {
			return std::unexpected(corrected.error());
		}

		auto recheck = DxbcInspector{}.Inspect(ByteView{ corrected->data(), corrected->size() });
		if (!recheck) {
			return std::unexpected(recheck.error());
		}
		const auto newTemps = FindTemps(*recheck);
		if (recheck->Instructions().size() != baseContainer->Instructions().size() + 4 ||
			recheck->ShaderTokenCount() != baseContainer->ShaderTokenCount() + kTotalInsertedTokenCount ||
			!newTemps || newTemps->Count != baseTemps->Count || !HasClamp(*recheck) || !HasDirectClamp(*recheck)) {
			return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, anchor->InsertionTokenOffset });
		}

		return DxbcReflectedLightLogClampPatchResult{
			.Bytes = std::move(*corrected),
			.InsertionTokenOffset = anchor->InsertionTokenOffset,
			.InsertionFileOffset = baseContainer->ShaderStreamFileOffset() + anchor->InsertionTokenOffset * sizeof(std::uint32_t),
			.InsertedTokenCount = kTotalInsertedTokenCount,
			.DirectInsertionTokenOffset = directAnchor->InsertionTokenOffset,
			.DirectInsertionFileOffset = baseContainer->ShaderStreamFileOffset() + directAnchor->InsertionTokenOffset * sizeof(std::uint32_t),
			.DirectInsertedTokenCount = kDirectInsertedTokenCount,
			.OriginalTempCount = originalTemps->Count,
			.IncludesLambertGuard = includeLambertGuard,
		};
	}
	catch (...) {
		return std::unexpected(DxbcError{ DxbcErrorCode::InternalError, 0 });
	}
}
