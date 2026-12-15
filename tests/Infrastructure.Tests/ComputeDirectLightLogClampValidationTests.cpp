#include "Core/ComputeDirectLightShaderIdentity.h"
#include "Core/DxbcComputeDirectLightLogClampPatcher.h"
#include "Core/DxbcHashWriter.h"
#include "Core/DxbcInspector.h"
#include "TestShaderFixtures.h"

#include "ComputeDirectLight/cebde5e2-d5fea30b-434b973c-92e0a977/patched.inc"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11.h>

#ifndef NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT
#	error "NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT is required."
#endif
#ifndef NANBUSTER_COMPUTE_DIRECT_LIGHT_OUTPUT_ROOT
#	error "NANBUSTER_COMPUTE_DIRECT_LIGHT_OUTPUT_ROOT is required."
#endif

namespace
{
	int g_failures = 0;

	void Check(bool condition, const char* expression, const char* file, int line)
	{
		if (!condition) {
			++g_failures;
			std::cerr << "FAILED: " << expression << " (" << file << ':' << line << ")\n";
		}
	}

#define CHECK(expression) Check((expression), #expression, __FILE__, __LINE__)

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
		CHECK(corrected.size() == base.size() + 3);
		if (corrected.size() != base.size() + 3) {
			return;
		}
		std::size_t anchor = base.size();
		for (std::size_t i = 0; i + 8 < base.size(); ++i) {
			if (base[i] == "dp4 r2.w, cb0[4].xyzw, r7.xyzw" &&
				base[i + 1] == "dp4 r3.z, cb0[5].xyzw, r7.xyzw" &&
				base[i + 2] == "dp4 r3.w, cb0[6].xyzw, r7.xyzw" &&
				base[i + 3] == "log r13.x, r2.w" && base[i + 4] == "log r13.y, r3.z" &&
				base[i + 5] == "log r13.z, r3.w") {
				CHECK(anchor == base.size());
				anchor = i + 3;
			}
		}
		CHECK(anchor != base.size());
		if (anchor == base.size()) {
			return;
		}
		CHECK(corrected[anchor] == "max r2.w, r2.w, l(0.000000)");
		CHECK(corrected[anchor + 1] == "max r3.z, r3.z, l(0.000000)");
		CHECK(corrected[anchor + 2] == "max r3.w, r3.w, l(0.000000)");
		for (std::size_t i = 0; i < corrected.size(); ++i) {
			if (i >= anchor && i < anchor + 3) {
				continue;
			}
			const std::size_t expected = i < anchor ? i : i - 3;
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
	const std::filesystem::path outputRoot = std::filesystem::path(NANBUSTER_COMPUTE_DIRECT_LIGHT_OUTPUT_ROOT) /
		NaNBuster::ComputeDirectLightReferenceStem;
	const auto original = NaNBuster::TestFixtures::LoadBinaryFile(
		(std::filesystem::path(NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT) /
			NaNBuster::ComputeDirectLightReferenceStem / "original.dxbc").string());
	const auto corrected = NaNBuster::TestFixtures::LoadBinaryFile((outputRoot / "patched.dxbc").string());
	CHECK(original.size() == 7288);
	CHECK(corrected.size() == 7372);
	const NaNBuster::DxbcInspector inspector;
	const auto originalContainer = inspector.Inspect(NaNBuster::TestFixtures::AsByteView(original));
	const auto correctedContainer = inspector.Inspect(NaNBuster::TestFixtures::AsByteView(corrected));
	CHECK(originalContainer.has_value());
	CHECK(correctedContainer.has_value());
	if (originalContainer && correctedContainer) {
		CHECK(correctedContainer->Instructions().size() == originalContainer->Instructions().size() + 3);
		CHECK(correctedContainer->ShaderTokenCount() == originalContainer->ShaderTokenCount() + 21);
	}

	auto patched = NaNBuster::DxbcComputeDirectLightLogClampPatcher{}.Patch(*originalContainer);
	CHECK(patched.has_value());
	if (patched) {
		auto finalized = NaNBuster::DxbcHashWriter{}.Write(patched->Bytes);
		CHECK(finalized.has_value());
		CHECK(patched->Bytes == corrected);
	}
	CHECK(NaNBuster::Generated::ComputeDirectLight_cebde5e2Size == corrected.size());
	CHECK(std::equal(
		NaNBuster::Generated::ComputeDirectLight_cebde5e2.begin(),
		NaNBuster::Generated::ComputeDirectLight_cebde5e2.end(),
		reinterpret_cast<const std::uint8_t*>(corrected.data())));
	CheckAsmDiff(outputRoot / "original-normalized.asm", outputRoot / "patched.asm");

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
		ID3D11ComputeShader* raw = nullptr;
		const HRESULT result = device->CreateComputeShader(corrected.data(), corrected.size(), nullptr, &raw);
		std::unique_ptr<ID3D11ComputeShader, ReleaseDeleter> shader(raw);
		CHECK(SUCCEEDED(result));
		if (FAILED(result)) {
			std::cerr << "CreateComputeShader failed HRESULT=0x" << std::hex << result << std::dec << '\n';
		}
	}

	if (g_failures != 0) {
		std::cerr << "Infrastructure.ComputeDirectLightLogClampValidation: " << g_failures << " check(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Infrastructure.ComputeDirectLightLogClampValidation: all checks passed (ASM, determinism, embedded "
				 "bytes, D3D11 compute creation).\n";
	return EXIT_SUCCESS;
}
