#include "Core/AEShaderVariantIdentities.h"
#include "Core/ComputeDirectLightShaderIdentity.h"
#include "Core/IsotropicSpecularShaderIdentity.h"
#include "Core/LambertShaderIdentities.h"
#include "Infrastructure/EmbeddedShaderPatchRegistry.h"
#include "TestShaderFixtures.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <vector>

#ifndef NANBUSTER_CORRECTED_SHADER_PATH
#	error "NANBUSTER_CORRECTED_SHADER_PATH is required."
#endif
#ifndef NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT
#	error "NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT is required."
#endif
#ifndef NANBUSTER_ISOTROPIC_SHADER_OUTPUT_DIR
#	error "NANBUSTER_ISOTROPIC_SHADER_OUTPUT_DIR is required."
#endif
#ifndef NANBUSTER_AE_SHADER_OUTPUT_ROOT
#	error "NANBUSTER_AE_SHADER_OUTPUT_ROOT is required."
#endif

namespace
{
int g_failures = 0;

void Check(bool condition, const char *expression, const char *file, int line)
{
	if (!condition)
	{
		++g_failures;
		std::cerr << "FAILED: " << expression << " (" << file << ':' << line << ")\n";
	}
}

#define CHECK(expression) Check((expression), #expression, __FILE__, __LINE__)

auto ExpectedBytes(std::size_t index, const std::filesystem::path &outputRoot) -> std::vector<std::byte>
{
	if (index == 0)
	{
		return NaNBuster::TestFixtures::LoadCorrectedShader();
	}
	if (index == 35)
	{
		return NaNBuster::TestFixtures::LoadBinaryFile(
			(std::filesystem::path(NANBUSTER_ISOTROPIC_SHADER_OUTPUT_DIR) / "patched.dxbc").string());
	}
	if (index == 70)
	{
		return NaNBuster::TestFixtures::LoadBinaryFile((std::filesystem::path(NANBUSTER_AE_SHADER_OUTPUT_ROOT) /
													NaNBuster::AEIsotropicSpecularReferenceStem / "patched.dxbc")
													   .string());
	}
	if (index == 71)
	{
		return NaNBuster::TestFixtures::LoadBinaryFile(
			(std::filesystem::path(NANBUSTER_COMPUTE_DIRECT_LIGHT_OUTPUT_ROOT) /
				NaNBuster::ComputeDirectLightReferenceStem / "patched.dxbc").string());
	}
	if ((index >= 13 && index <= 16) || (index >= 48 && index <= 51))
	{
		const bool ae = index >= 48;
		const auto root = ae ? std::filesystem::path(NANBUSTER_AE_SHADER_OUTPUT_ROOT) : outputRoot;
		const auto &identity = ae ? NaNBuster::AELambertShaderIdentities[9] : NaNBuster::LambertShaderIdentities[9];
		const auto slot = ae ? index - 48 : index - 13;
		const char *filenames[] = {"direct-light-combined.dxbc", "direct-light-anisotropic.dxbc",
			"direct-light-lambert.dxbc", "direct-light-clamped.dxbc"};
		return NaNBuster::TestFixtures::LoadBinaryFile((root / identity.ReferenceStem / filenames[slot]).string());
	}
	if (index == 21 || index == 22 || index == 56 || index == 57)
	{
		const bool ae = index >= 56;
		const auto root = ae ? std::filesystem::path(NANBUSTER_AE_SHADER_OUTPUT_ROOT) : outputRoot;
		const auto &identity = ae ? NaNBuster::AELambertShaderIdentities[6] : NaNBuster::LambertShaderIdentities[6];
		const bool combined = index == 21 || index == 56;
		return NaNBuster::TestFixtures::LoadBinaryFile((root / identity.ReferenceStem /
			(combined ? "combined-reflected-light.dxbc" : "reflected-light-clamped.dxbc")).string());
	}
	if (index == 19 || index == 20 || index == 54 || index == 55)
	{
		const bool ae = index >= 54;
		const auto root = ae ? std::filesystem::path(NANBUSTER_AE_SHADER_OUTPUT_ROOT) : outputRoot;
		const auto &identity = ae ? NaNBuster::AELambertShaderIdentities[4] : NaNBuster::LambertShaderIdentities[4];
		const bool combined = index == 19 || index == 54;
		return NaNBuster::TestFixtures::LoadBinaryFile((root / identity.ReferenceStem /
			(combined ? "combined-reflected-light.dxbc" : "reflected-light-clamped.dxbc")).string());
	}
	if (index >= 23 && index <= 34)
	{
		return NaNBuster::TestFixtures::LoadBinaryFile(
			(outputRoot / NaNBuster::LambertShaderIdentities[index - 23].ReferenceStem / "patched.dxbc").string());
	}
	if (index >= 58 && index <= 69)
	{
		return NaNBuster::TestFixtures::LoadBinaryFile((std::filesystem::path(NANBUSTER_AE_SHADER_OUTPUT_ROOT) /
			NaNBuster::AELambertShaderIdentities[index - 58].ReferenceStem / "patched.dxbc").string());
	}
	if ((index >= 36 && index <= 47) || index == 52 || index == 53)
	{
		const std::size_t targetIndices[] = {1, 11, 2, 3, 5, 7};
		const bool directTarget = index >= 52;
		const auto pair = directTarget ? index - 52 : index - 36;
		const auto targetIndex = directTarget ? 9 : targetIndices[pair / 2];
		const auto targetRoot = std::filesystem::path(NANBUSTER_AE_SHADER_OUTPUT_ROOT) /
			NaNBuster::AELambertShaderIdentities[targetIndex].ReferenceStem;
		return NaNBuster::TestFixtures::LoadBinaryFile(
			(targetRoot / (pair % 2 == 0 ? "combined.dxbc" : "anisotropic-clamped.dxbc")).string());
	}
	const std::size_t targetIndices[] = {1, 11, 2, 3, 5, 7};
	const bool directTarget = index == 17 || index == 18;
	const auto pair = directTarget ? index - 17 : index - 1;
	const auto targetIndex = directTarget ? 9 : targetIndices[pair / 2];
	const auto targetRoot = outputRoot / NaNBuster::LambertShaderIdentities[targetIndex].ReferenceStem;
	return NaNBuster::TestFixtures::LoadBinaryFile(
		(targetRoot / (pair % 2 == 0 ? "combined.dxbc" : "anisotropic-clamped.dxbc")).string());
}
} // namespace

auto main() -> int
{
	const NaNBuster::EmbeddedShaderPatchRegistry registry;
	const auto entries = registry.Entries();
	CHECK(entries.size() == 72);

	const std::filesystem::path outputRoot = NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT;
	for (std::size_t i = 0; i < entries.size(); ++i)
	{
		const auto &entry = entries[i];
		const auto expectedBytes = ExpectedBytes(i, outputRoot);
		CHECK(entry.CorrectedBytecode.size() == expectedBytes.size());
		CHECK(std::equal(entry.CorrectedBytecode.begin(), entry.CorrectedBytecode.end(), expectedBytes.begin()));

		if (i == 0)
		{
			CHECK(entry.Fix == NaNBuster::FixId::Color0LogClamp);
			CHECK(entry.SourceIdentity == &NaNBuster::OriginalTargetIdentity);
		}
		else if (i <= 12)
		{
			const std::size_t targetIndices[] = {1, 11, 2, 3, 5, 7};
			const auto pair = i - 1;
			CHECK(entry.Fix == (pair % 2 == 0 ? NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp
											  : NaNBuster::FixId::AnisotropicSpecularClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::LambertShaderIdentities[targetIndices[pair / 2]].Identity);
		}
		else if (i <= 16)
		{
			const NaNBuster::FixId fixes[] = {
				NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClampAndReflectedLightLogClamp,
				NaNBuster::FixId::AnisotropicSpecularClampWithReflectedLightLogClamp,
				NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp,
				NaNBuster::FixId::ReflectedLightLogClamp};
			CHECK(entry.Fix == fixes[i - 13]);
			CHECK(entry.SourceIdentity == &NaNBuster::LambertShaderIdentities[9].Identity);
		}
		else if (i <= 18)
		{
			CHECK(entry.Fix == (i == 17 ? NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp
										 : NaNBuster::FixId::AnisotropicSpecularClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::LambertShaderIdentities[9].Identity);
		}
		else if (i <= 20)
		{
			CHECK(entry.Fix == (i == 19 ? NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp
										 : NaNBuster::FixId::ReflectedLightLogClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::LambertShaderIdentities[4].Identity);
		}
		else if (i <= 22)
		{
			CHECK(entry.Fix == (i == 21 ? NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp
										 : NaNBuster::FixId::ReflectedLightLogClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::LambertShaderIdentities[6].Identity);
		}
		else if (i <= 34)
		{
			CHECK(entry.Fix == NaNBuster::FixId::LambertDecodeGuard);
			CHECK(entry.SourceIdentity == &NaNBuster::LambertShaderIdentities[i - 23].Identity);
		}
		else if (i == 35)
		{
			CHECK(entry.Fix == NaNBuster::FixId::IsotropicSpecularAA);
			CHECK(entry.SourceIdentity == &NaNBuster::IsotropicSpecularTargetIdentity);
		}
		else if (i <= 47)
		{
			const std::size_t targetIndices[] = {1, 11, 2, 3, 5, 7};
			const auto pair = i - 36;
			CHECK(entry.Fix == (pair % 2 == 0 ? NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp
											  : NaNBuster::FixId::AnisotropicSpecularClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::AELambertShaderIdentities[targetIndices[pair / 2]].Identity);
		}
		else if (i <= 51)
		{
			const NaNBuster::FixId fixes[] = {
				NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClampAndReflectedLightLogClamp,
				NaNBuster::FixId::AnisotropicSpecularClampWithReflectedLightLogClamp,
				NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp,
				NaNBuster::FixId::ReflectedLightLogClamp};
			CHECK(entry.Fix == fixes[i - 48]);
			CHECK(entry.SourceIdentity == &NaNBuster::AELambertShaderIdentities[9].Identity);
		}
		else if (i <= 53)
		{
			CHECK(entry.Fix == (i == 52 ? NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp
										 : NaNBuster::FixId::AnisotropicSpecularClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::AELambertShaderIdentities[9].Identity);
		}
		else if (i <= 55)
		{
			CHECK(entry.Fix == (i == 54 ? NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp
										 : NaNBuster::FixId::ReflectedLightLogClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::AELambertShaderIdentities[4].Identity);
		}
		else if (i <= 57)
		{
			CHECK(entry.Fix == (i == 56 ? NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp
										 : NaNBuster::FixId::ReflectedLightLogClamp));
			CHECK(entry.SourceIdentity == &NaNBuster::AELambertShaderIdentities[6].Identity);
		}
		else if (i <= 69)
		{
			CHECK(entry.Fix == NaNBuster::FixId::LambertDecodeGuard);
			CHECK(entry.SourceIdentity == &NaNBuster::AELambertShaderIdentities[i - 58].Identity);
		}
		else if (i == 70)
		{
			CHECK(entry.Fix == NaNBuster::FixId::IsotropicSpecularAA);
			CHECK(entry.SourceIdentity == &NaNBuster::AEIsotropicSpecularTargetIdentity);
		}
		else
		{
			CHECK(entry.Fix == NaNBuster::FixId::ReflectedLightLogClamp);
			CHECK(entry.SourceIdentity == &NaNBuster::ComputeDirectLightTargetIdentity);
		}
	}

	CHECK(registry.Entries().data() == entries.data());
	const NaNBuster::EmbeddedShaderPatchRegistry second;
	CHECK(second.Entries().data() == entries.data());

	static_assert(static_cast<int>(NaNBuster::FixId::IsotropicSpecularAA) == 4);
	static_assert(static_cast<int>(NaNBuster::FixId::ReflectedLightLogClamp) == 5);
	static_assert(static_cast<int>(NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp) == 6);
	static_assert(static_cast<int>(
		NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClampAndReflectedLightLogClamp) == 7);
	static_assert(static_cast<int>(NaNBuster::FixId::AnisotropicSpecularClampWithReflectedLightLogClamp) == 8);
	constexpr NaNBuster::FixPolicy defaults;
	CHECK(defaults.IsEnabled(NaNBuster::FixId::Color0LogClamp));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::LambertDecodeGuard));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClamp));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::IsotropicSpecularAA));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::ReflectedLightLogClamp));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClampAndReflectedLightLogClamp));
	CHECK(defaults.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClampWithReflectedLightLogClamp));
	constexpr NaNBuster::FixPolicy colorOff{.Color0LogClampEnabled = false, .LambertDecodeGuardEnabled = true};
	CHECK(!colorOff.IsEnabled(NaNBuster::FixId::Color0LogClamp));
	CHECK(colorOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuard));
	constexpr NaNBuster::FixPolicy lambertOff{.Color0LogClampEnabled = true, .LambertDecodeGuardEnabled = false};
	CHECK(lambertOff.IsEnabled(NaNBuster::FixId::Color0LogClamp));
	CHECK(!lambertOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuard));
	CHECK(lambertOff.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClamp));
	CHECK(!lambertOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp));
	CHECK(lambertOff.IsEnabled(NaNBuster::FixId::ReflectedLightLogClamp));
	CHECK(!lambertOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp));
	CHECK(!lambertOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClampAndReflectedLightLogClamp));
	CHECK(lambertOff.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClampWithReflectedLightLogClamp));
	constexpr NaNBuster::FixPolicy anisotropicOff{
		.Color0LogClampEnabled = true, .LambertDecodeGuardEnabled = true, .AnisotropicSpecularClampEnabled = false};
	CHECK(!anisotropicOff.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClamp));
	CHECK(!anisotropicOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp));
	CHECK(!anisotropicOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClampAndReflectedLightLogClamp));
	CHECK(!anisotropicOff.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClampWithReflectedLightLogClamp));
	CHECK(anisotropicOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp));
	CHECK(anisotropicOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuard));
	constexpr NaNBuster::FixPolicy bothOff{
		.Color0LogClampEnabled = false, .LambertDecodeGuardEnabled = false, .AnisotropicSpecularClampEnabled = false};
	CHECK(!bothOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClamp));
	constexpr NaNBuster::FixPolicy isotropicOff{.IsotropicSpecularAAEnabled = false};
	CHECK(!isotropicOff.IsEnabled(NaNBuster::FixId::IsotropicSpecularAA));
	CHECK(isotropicOff.IsEnabled(NaNBuster::FixId::Color0LogClamp));
	CHECK(isotropicOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuard));
	CHECK(isotropicOff.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClamp));
	constexpr NaNBuster::FixPolicy reflectedLightOff{.ReflectedLightLogClampEnabled = false};
	CHECK(!reflectedLightOff.IsEnabled(NaNBuster::FixId::ReflectedLightLogClamp));
	CHECK(!reflectedLightOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithReflectedLightLogClamp));
	CHECK(!reflectedLightOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuardWithAnisotropicSpecularClampAndReflectedLightLogClamp));
	CHECK(!reflectedLightOff.IsEnabled(NaNBuster::FixId::AnisotropicSpecularClampWithReflectedLightLogClamp));
	CHECK(reflectedLightOff.IsEnabled(NaNBuster::FixId::LambertDecodeGuard));

	NaNBuster::ByteView surviving;
	NaNBuster::ByteView survivingAE;
	{
		const NaNBuster::EmbeddedShaderPatchRegistry scoped;
		surviving = scoped.Entries()[23].CorrectedBytecode;
		survivingAE = scoped.Entries()[58].CorrectedBytecode;
	}
	const auto expected = ExpectedBytes(23, outputRoot);
	CHECK(std::equal(surviving.begin(), surviving.end(), expected.begin()));
	const auto expectedAE = ExpectedBytes(58, outputRoot);
	CHECK(std::equal(survivingAE.begin(), survivingAE.end(), expectedAE.begin()));

	if (g_failures != 0)
	{
		std::cerr << "Infrastructure.EmbeddedShaderPatchRegistry: " << g_failures << " check(s) failed.\n";
		return EXIT_FAILURE;
	}
	std::cout << "Infrastructure.EmbeddedShaderPatchRegistry: all checks passed (72 immutable entries, stable views, "
				 "policy tags).\n";
	return EXIT_SUCCESS;
}
