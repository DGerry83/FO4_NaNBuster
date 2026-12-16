#include "Core/AEShaderVariantIdentities.h"
#include "Core/DxbcDirectLightLogClampPatcher.h"
#include "Core/DxbcHashWriter.h"
#include "Core/DxbcInspector.h"
#include "TestShaderFixtures.h"

#include "262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-clamped.inc"
#include "262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-lambert.inc"
#include "262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-anisotropic.inc"
#include "262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-combined.inc"
#include "AEShaderVariants/262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-clamped.inc"
#include "AEShaderVariants/262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-lambert.inc"
#include "AEShaderVariants/262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-anisotropic.inc"
#include "AEShaderVariants/262c37a4-f4966781-271cf8ba-64c06ec1/direct-light-combined.inc"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <d3d11.h>

#ifndef NANBUSTER_LAMBERT_REFERENCE_ROOT
#	error "NANBUSTER_LAMBERT_REFERENCE_ROOT is required."
#endif
#ifndef NANBUSTER_AE_REFERENCE_ROOT
#	error "NANBUSTER_AE_REFERENCE_ROOT is required."
#endif
#ifndef NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT
#	error "NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT is required."
#endif
#ifndef NANBUSTER_AE_SHADER_OUTPUT_ROOT
#	error "NANBUSTER_AE_SHADER_OUTPUT_ROOT is required."
#endif

namespace
{
	using Bytes = std::vector<std::byte>;

	struct GeneratedPayload
	{
		const std::uint8_t* Data;
		std::size_t Size;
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

	template <std::size_t N>
	constexpr auto PayloadOf(const std::array<std::uint8_t, N>& value) -> GeneratedPayload
	{
		return { value.data(), value.size() };
	}

	auto GeneratedFor(std::size_t runtime, std::size_t mode) -> GeneratedPayload
	{
		using namespace NaNBuster::Generated;
		if (runtime == 0) {
			switch (mode) {
			case 0:
				return PayloadOf(DirectLight_262c37a4);
			case 1:
				return PayloadOf(DirectLightLambert_262c37a4);
			case 2:
				return PayloadOf(DirectLightAnisotropic_262c37a4);
			default:
				return PayloadOf(DirectLightCombined_262c37a4);
			}
		}
		switch (mode) {
		case 0:
			return PayloadOf(AE_DirectLight_262c37a4);
		case 1:
			return PayloadOf(AE_DirectLightLambert_262c37a4);
		case 2:
			return PayloadOf(AE_DirectLightAnisotropic_262c37a4);
		default:
			return PayloadOf(AE_DirectLightCombined_262c37a4);
		}
	}

	auto ReadLines(const std::filesystem::path& path) -> std::vector<std::string>
	{
		std::ifstream stream(path);
		if (!stream.is_open()) {
			throw std::runtime_error("failed to open ASM: " + path.string());
		}
		std::vector<std::string> lines;
		for (std::string line; std::getline(stream, line);) {
			if (!line.empty() && line.back() == '\r') {
				line.pop_back();
			}
			const auto first = line.find_first_not_of(" \t");
			if (first == std::string::npos || line.starts_with("Shader hash") || line.starts_with("//")) {
				continue;
			}
			const auto last = line.find_last_not_of(" \t");
			lines.push_back(line.substr(first, last - first + 1));
		}
		return lines;
	}

	void CheckAsmDiff(const std::filesystem::path& basePath, const std::filesystem::path& correctedPath)
	{
		const auto base = ReadLines(basePath);
		const auto corrected = ReadLines(correctedPath);
		CHECK(corrected.size() == base.size() + 6);
		if (corrected.size() != base.size() + 6) {
			return;
		}

		std::size_t firstAnchor = base.size();
		std::size_t secondAnchor = base.size();
		for (std::size_t i = 0; i + 9 < base.size(); ++i) {
			if (base[i].starts_with("dp4 ") && base[i + 1].starts_with("dp4 ") && base[i + 2].starts_with("dp4 ") &&
				base[i + 3].starts_with("log ") && base[i + 4].starts_with("log ") && base[i + 5].starts_with("log ") &&
				base[i + 6].starts_with("mul ") && base[i + 7].starts_with("exp ")) {
				if (base[i + 8].starts_with("dp3 ")) {
					CHECK(firstAnchor == base.size());
					firstAnchor = i + 3;
				}
				else if (base[i + 8].starts_with("mul ") && base[i + 9].starts_with("mul ")) {
					CHECK(secondAnchor == base.size());
					secondAnchor = i + 3;
				}
			}
		}
		CHECK(firstAnchor != base.size());
		CHECK(secondAnchor != base.size());
		if (firstAnchor == base.size() || secondAnchor == base.size()) {
			return;
		}

		std::size_t correctedIndex = 0;
		for (std::size_t baseIndex = 0; baseIndex < base.size(); ++baseIndex) {
			if (baseIndex == firstAnchor) {
				CHECK(corrected[correctedIndex] == "max r0.z, r0.z, l(0.000000)");
				CHECK(corrected[correctedIndex + 1] == "max r0.w, r0.w, l(0.000000)");
				CHECK(corrected[correctedIndex + 2] == "max r5.w, r5.w, l(0.000000)");
				correctedIndex += 3;
			}
			if (baseIndex == secondAnchor) {
				CHECK(corrected[correctedIndex] == "max r9.w, r9.w, l(0.000000)");
				CHECK(corrected[correctedIndex + 1] == "max r11.x, r11.x, l(0.000000)");
				CHECK(corrected[correctedIndex + 2] == "max r10.x, r10.x, l(0.000000)");
				correctedIndex += 3;
			}
			CHECK(corrected[correctedIndex] == base[baseIndex]);
			++correctedIndex;
		}
		CHECK(correctedIndex == corrected.size());
	}

	auto TempCount(const NaNBuster::DxbcContainerView& container) -> std::uint32_t
	{
		for (const auto& instruction : container.Instructions()) {
			if (instruction.Opcode == 104) {
				const auto& stream = container.ShaderStream();
				return static_cast<std::uint32_t>(std::to_integer<std::uint32_t>(stream[(instruction.TokenOffset + 1) * 4]));
			}
		}
		return 0;
	}

	struct ReleaseDeleter
	{
		template <typename T>
		void operator()(T* pointer) const
		{
			if (pointer != nullptr) {
				pointer->Release();
			}
		}
	};
}

auto main() -> int
{
	const std::array<NaNBuster::LambertShaderIdentity, 2> identities{
		NaNBuster::LambertShaderIdentities[9],
		NaNBuster::AELambertShaderIdentities[9],
	};
	const std::array<std::filesystem::path, 2> referenceRoots{
		NANBUSTER_LAMBERT_REFERENCE_ROOT,
		NANBUSTER_AE_REFERENCE_ROOT,
	};
	const std::array<std::filesystem::path, 2> outputRoots{
		NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT,
		NANBUSTER_AE_SHADER_OUTPUT_ROOT,
	};
	constexpr std::array<std::string_view, 4> filenames{
		"direct-light-clamped",
		"direct-light-lambert",
		"direct-light-anisotropic",
		"direct-light-combined",
	};
	constexpr std::array<std::string_view, 4> baseFilenames{
		"original-normalized",
		"patched",
		"anisotropic-clamped",
		"combined",
	};
	constexpr std::array<std::array<std::size_t, 4>, 2> expectedSizes{
		std::array<std::size_t, 4>{ 26472, 26640, 26500, 26668 },
		std::array<std::size_t, 4>{ 26460, 26628, 26488, 26656 },
	};
	const NaNBuster::DxbcInspector inspector;
	const NaNBuster::DxbcDirectLightLogClampPatcher patcher;
	const NaNBuster::DxbcHashWriter hashWriter;

	for (std::size_t runtime = 0; runtime < identities.size(); ++runtime) {
		const auto& identity = identities[runtime];
		const auto outputRoot = outputRoots[runtime] / identity.ReferenceStem;
		const auto original = NaNBuster::TestFixtures::LoadBinaryFile(
			(referenceRoots[runtime] / identity.ReferenceStem / "original.dxbc").string());
		const auto originalContainer = inspector.Inspect(NaNBuster::TestFixtures::AsByteView(original));
		CHECK(originalContainer.has_value());
		if (!originalContainer) {
			continue;
		}

		for (std::size_t mode = 0; mode < filenames.size(); ++mode) {
			const bool lambert = (mode & 1u) != 0;
			const bool anisotropic = (mode & 2u) != 0;
			const auto corrected = NaNBuster::TestFixtures::LoadBinaryFile(
				(outputRoot / (std::string(filenames[mode]) + ".dxbc")).string());
			CHECK(corrected.size() == expectedSizes[runtime][mode]);
			const auto correctedContainer = inspector.Inspect(NaNBuster::TestFixtures::AsByteView(corrected));
			CHECK(correctedContainer.has_value());

			const auto base = mode == 0 ? original : NaNBuster::TestFixtures::LoadBinaryFile(
				(outputRoot / (std::string(baseFilenames[mode]) + ".dxbc")).string());
			const auto baseContainer = inspector.Inspect(NaNBuster::TestFixtures::AsByteView(base));
			CHECK(baseContainer.has_value());
			if (correctedContainer && baseContainer) {
				CHECK(correctedContainer->Instructions().size() == baseContainer->Instructions().size() + 6);
				CHECK(correctedContainer->ShaderTokenCount() == baseContainer->ShaderTokenCount() + 42);
				CHECK(TempCount(*correctedContainer) == TempCount(*baseContainer));
			}

			auto patched = patcher.Patch(*originalContainer, identity, lambert, anisotropic);
			CHECK(patched.has_value());
			if (patched) {
				auto finalized = hashWriter.Write(patched->Bytes);
				CHECK(finalized.has_value());
				CHECK(patched->Bytes == corrected);
			}
			const auto generated = GeneratedFor(runtime, mode);
			CHECK(generated.Size == corrected.size());
			CHECK(std::equal(generated.Data, generated.Data + generated.Size,
				reinterpret_cast<const std::uint8_t*>(corrected.data())));

			CheckAsmDiff(
				outputRoot / (std::string(baseFilenames[mode]) + ".asm"),
				outputRoot / (std::string(filenames[mode]) + ".asm"));
		}
	}

	std::unique_ptr<ID3D11Device, ReleaseDeleter> device;
	HRESULT deviceResult = E_FAIL;
	for (const D3D_DRIVER_TYPE type : { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP }) {
		ID3D11Device* rawDevice = nullptr;
		deviceResult = D3D11CreateDevice(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &rawDevice, nullptr, nullptr);
		if (SUCCEEDED(deviceResult)) {
			device.reset(rawDevice);
			break;
		}
	}
	CHECK(SUCCEEDED(deviceResult));
	if (device) {
		for (std::size_t runtime = 0; runtime < identities.size(); ++runtime) {
			const auto outputRoot = outputRoots[runtime] / identities[runtime].ReferenceStem;
			for (const auto filename : filenames) {
				const auto corrected = NaNBuster::TestFixtures::LoadBinaryFile(
					(outputRoot / (std::string(filename) + ".dxbc")).string());
				ID3D11PixelShader* raw = nullptr;
				const HRESULT result = device->CreatePixelShader(corrected.data(), corrected.size(), nullptr, &raw);
				std::unique_ptr<ID3D11PixelShader, ReleaseDeleter> shader(raw);
				CHECK(SUCCEEDED(result));
				if (FAILED(result)) {
					std::cerr << "CreatePixelShader failed runtime=" << runtime << " mode=" << filename
							  << " HRESULT=0x" << std::hex << result << std::dec << '\n';
				}
			}
		}
	}

	if (g_failures != 0) {
		std::cerr << "Infrastructure.DirectLightLogClampValidation: " << g_failures << " check(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Infrastructure.DirectLightLogClampValidation: all checks passed (eight payloads, dual ASM groups, "
				 "determinism, embedded bytes, D3D11 creation).\n";
	return EXIT_SUCCESS;
}
