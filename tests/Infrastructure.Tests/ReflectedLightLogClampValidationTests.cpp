#include "Core/AEShaderVariantIdentities.h"
#include "Core/DxbcHashWriter.h"
#include "Core/DxbcInspector.h"
#include "Core/DxbcReflectedLightLogClampPatcher.h"
#include "TestShaderFixtures.h"

#include "def41f6e-9dbcf63b-4c43cf22-4eea0bb4/reflected-light-clamped.inc"
#include "def41f6e-9dbcf63b-4c43cf22-4eea0bb4/combined-reflected-light.inc"
#include "AEShaderVariants/def41f6e-9dbcf63b-4c43cf22-4eea0bb4/reflected-light-clamped.inc"
#include "AEShaderVariants/def41f6e-9dbcf63b-4c43cf22-4eea0bb4/combined-reflected-light.inc"
#include "d75dfae6-af7b9aa5-1a0374d8-3d186619/reflected-light-clamped.inc"
#include "d75dfae6-af7b9aa5-1a0374d8-3d186619/combined-reflected-light.inc"
#include "AEShaderVariants/d75dfae6-af7b9aa5-1a0374d8-3d186619/reflected-light-clamped.inc"
#include "AEShaderVariants/d75dfae6-af7b9aa5-1a0374d8-3d186619/combined-reflected-light.inc"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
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

	auto GeneratedFor(std::size_t target, bool combined) -> GeneratedPayload
	{
		using namespace NaNBuster::Generated;
		if (target == 0) {
			return combined ? PayloadOf(CombinedReflectedLight_def41f6e) : PayloadOf(ReflectedLight_def41f6e);
		}
		if (target == 1) {
			return combined ? PayloadOf(AE_CombinedReflectedLight_def41f6e) : PayloadOf(AE_ReflectedLight_def41f6e);
		}
		if (target == 2) {
			return combined ? PayloadOf(CombinedReflectedLight_d75dfae6) : PayloadOf(ReflectedLight_d75dfae6);
		}
		return combined ? PayloadOf(AE_CombinedReflectedLight_d75dfae6) : PayloadOf(AE_ReflectedLight_d75dfae6);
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
		CHECK(corrected.size() == base.size() + 4);
		if (corrected.size() != base.size() + 4) {
			return;
		}

		std::size_t directAnchor = base.size();
		std::size_t anchor = base.size();
		for (std::size_t i = 0; i + 8 < base.size(); ++i) {
			if (base[i].starts_with("dp4 ") && base[i + 1].starts_with("dp4 ") && base[i + 2].starts_with("dp4 ") &&
				base[i + 3].starts_with("log ") && base[i + 4].starts_with("log ") && base[i + 5].starts_with("log ") &&
				base[i + 6].starts_with("mul ") && base[i + 7].starts_with("exp ")) {
				if (base[i + 8].starts_with("dp3 ")) {
					CHECK(directAnchor == base.size());
					directAnchor = i + 3;
				} else if (base[i + 8].starts_with("mul ")) {
					CHECK(anchor == base.size());
					anchor = i + 3;
				}
			}
		}
		CHECK(directAnchor != base.size());
		CHECK(anchor != base.size());
		if (directAnchor == base.size() || anchor == base.size()) {
			return;
		}
		CHECK(corrected[directAnchor] == "max r0.w, r0.w, l(0.000000)");
		CHECK(corrected[directAnchor + 1] == "max r1.x, r1.x, l(0.000000)");
		CHECK(corrected[directAnchor + 2] == "max r1.y, r1.y, l(0.000000)");
		CHECK(corrected[anchor + 3] == "max r0.yzw, r0.yyzw, l(0.000000, 0.000000, 0.000000, 0.000000)");
		for (std::size_t i = 0; i < corrected.size(); ++i) {
			if ((i >= directAnchor && i < directAnchor + 3) || i == anchor + 3) {
				continue;
			}
			const std::size_t expected = i < directAnchor ? i : i < anchor + 3 ? i - 3 : i - 4;
			CHECK(corrected[i] == base[expected]);
		}
	}

	void Check5764AsmDiff(const std::filesystem::path& basePath, const std::filesystem::path& correctedPath)
	{
		const auto base = ReadLines(basePath);
		const auto corrected = ReadLines(correctedPath);
		CHECK(corrected.size() == base.size() + 1);
		if (corrected.size() != base.size() + 1) {
			return;
		}
		std::size_t anchor = base.size();
		for (std::size_t i = 0; i + 8 < base.size(); ++i) {
			if (base[i].starts_with("dp4 ") && base[i + 1].starts_with("dp4 ") && base[i + 2].starts_with("dp4 ") &&
				base[i + 3].starts_with("log ") && base[i + 4].starts_with("log ") && base[i + 5].starts_with("log ") &&
				base[i + 6].starts_with("mul ") && base[i + 7].starts_with("exp ") && base[i + 8].starts_with("mad ")) {
				CHECK(anchor == base.size());
				anchor = i + 3;
			}
		}
		CHECK(anchor != base.size());
		if (anchor == base.size()) {
			return;
		}
		CHECK(corrected[anchor] == "max r0.yzw, r0.yyzw, l(0.000000, 0.000000, 0.000000, 0.000000)");
		for (std::size_t i = 0; i < corrected.size(); ++i) {
			if (i == anchor) {
				continue;
			}
			const std::size_t expected = i < anchor ? i : i - 1;
			CHECK(corrected[i] == base[expected]);
		}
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
	const std::array<NaNBuster::LambertShaderIdentity, 4> identities{
		NaNBuster::LambertShaderIdentities[4],
		NaNBuster::AELambertShaderIdentities[4],
		NaNBuster::LambertShaderIdentities[6],
		NaNBuster::AELambertShaderIdentities[6],
	};
	const std::array<std::filesystem::path, 4> referenceRoots{
		NANBUSTER_LAMBERT_REFERENCE_ROOT,
		NANBUSTER_AE_REFERENCE_ROOT,
		NANBUSTER_LAMBERT_REFERENCE_ROOT,
		NANBUSTER_AE_REFERENCE_ROOT,
	};
	const std::array<std::filesystem::path, 4> outputRoots{
		NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT,
		NANBUSTER_AE_SHADER_OUTPUT_ROOT,
		NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT,
		NANBUSTER_AE_SHADER_OUTPUT_ROOT,
	};
	const NaNBuster::DxbcInspector inspector;
	const NaNBuster::DxbcReflectedLightLogClampPatcher patcher;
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

		const bool is5764 = identity.ReferenceStem == NaNBuster::LambertShaderIdentities[6].ReferenceStem;
		for (const bool combined : { false, true }) {
			const auto filename = combined ? "combined-reflected-light.dxbc" : "reflected-light-clamped.dxbc";
			const auto corrected = NaNBuster::TestFixtures::LoadBinaryFile((outputRoot / filename).string());
			CHECK(corrected.size() == original.size() + (is5764 ? (combined ? 208u : 40u) : (combined ? 292u : 124u)));
			auto correctedContainer = inspector.Inspect(NaNBuster::TestFixtures::AsByteView(corrected));
			CHECK(correctedContainer.has_value());
			if (correctedContainer) {
				CHECK(correctedContainer->Instructions().size() == originalContainer->Instructions().size() +
					(is5764 ? (combined ? 7u : 1u) : (combined ? 10u : 4u)));
				CHECK(correctedContainer->ShaderTokenCount() == originalContainer->ShaderTokenCount() +
					(is5764 ? (combined ? 52u : 10u) : (combined ? 73u : 31u)));
			}

			auto patched = patcher.Patch(*originalContainer, identity, combined);
			CHECK(patched.has_value());
			if (patched) {
				auto finalized = hashWriter.Write(patched->Bytes);
				CHECK(finalized.has_value());
				CHECK(patched->Bytes == corrected);
			}
			const auto generated = GeneratedFor(runtime, combined);
			CHECK(generated.Size == corrected.size());
			CHECK(std::equal(generated.Data, generated.Data + generated.Size,
				reinterpret_cast<const std::uint8_t*>(corrected.data())));

			const auto baseAsm = combined ? outputRoot / "patched.asm" : outputRoot / "original-normalized.asm";
			const auto correctedAsm = combined ? outputRoot / "combined-reflected-light.asm" : outputRoot / "reflected-light-clamped.asm";
			if (is5764) {
				Check5764AsmDiff(baseAsm, correctedAsm);
			} else {
				CheckAsmDiff(baseAsm, correctedAsm);
			}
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
			for (const bool combined : { false, true }) {
				const auto filename = combined ? "combined-reflected-light.dxbc" : "reflected-light-clamped.dxbc";
				const auto corrected = NaNBuster::TestFixtures::LoadBinaryFile((outputRoot / filename).string());
				ID3D11PixelShader* raw = nullptr;
				const HRESULT result = device->CreatePixelShader(corrected.data(), corrected.size(), nullptr, &raw);
				std::unique_ptr<ID3D11PixelShader, ReleaseDeleter> shader(raw);
				CHECK(SUCCEEDED(result));
				if (FAILED(result)) {
					std::cerr << "CreatePixelShader failed runtime=" << runtime << " combined=" << combined
							  << " HRESULT=0x" << std::hex << result << std::dec << '\n';
				}
			}
		}
	}

	if (g_failures != 0) {
		std::cerr << "Infrastructure.ReflectedLightLogClampValidation: " << g_failures << " check(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Infrastructure.ReflectedLightLogClampValidation: all checks passed (eight payloads, 5641/5764 ASM, "
				 "determinism, embedded bytes, D3D11 creation).\n";
	return EXIT_SUCCESS;
}
