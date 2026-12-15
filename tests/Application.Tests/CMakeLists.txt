add_executable(Application.ShaderPatchService.Tests ShaderPatchServiceTests.cpp)

target_link_libraries(Application.ShaderPatchService.Tests PRIVATE NaNBuster.Application)

target_include_directories(
	Application.ShaderPatchService.Tests
	PRIVATE
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/tests"
)

target_compile_definitions(
	Application.ShaderPatchService.Tests
	PRIVATE
		NANBUSTER_ORIGINAL_SHADER_PATH="${CMAKE_SOURCE_DIR}/references/shaders/PS49B6A21CI0O1/original.dxbc"
		NANBUSTER_CORRECTED_SHADER_PATH="${NANBUSTER_PATCHED_DXBC}"
)

add_dependencies(Application.ShaderPatchService.Tests NaNBuster.GeneratedShader)

add_test(NAME Application.ShaderPatchService COMMAND Application.ShaderPatchService.Tests)


add_executable(Application.ScopedShaderPatchService.Tests ScopedShaderPatchServiceTests.cpp)

target_link_libraries(Application.ScopedShaderPatchService.Tests PRIVATE NaNBuster.Application)

target_include_directories(
	Application.ScopedShaderPatchService.Tests
	PRIVATE
		"${CMAKE_SOURCE_DIR}/src"
		"${CMAKE_SOURCE_DIR}/tests"
)

target_compile_definitions(
	Application.ScopedShaderPatchService.Tests
	PRIVATE
		NANBUSTER_ORIGINAL_SHADER_PATH="${CMAKE_SOURCE_DIR}/references/shaders/PS49B6A21CI0O1/original.dxbc"
		NANBUSTER_CORRECTED_SHADER_PATH="${NANBUSTER_PATCHED_DXBC}"
		NANBUSTER_LAMBERT_REFERENCE_ROOT="${CMAKE_SOURCE_DIR}/references/shaders/LambertDecode"
		NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT="${NANBUSTER_LAMBERT_SHADER_OUTPUT_ROOT}"
		NANBUSTER_ISOTROPIC_ORIGINAL_PATH="${CMAKE_SOURCE_DIR}/references/shaders/IsotropicSpecularAA/f4b2da50-c279fcd9-bd60ba4f-6a804632/original.dxbc"
		NANBUSTER_AE_REFERENCE_ROOT="${NANBUSTER_AE_REFERENCE_ROOT}"
		NANBUSTER_AE_SHADER_OUTPUT_ROOT="${NANBUSTER_AE_SHADER_OUTPUT_ROOT}"
		NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT="${NANBUSTER_COMPUTE_DIRECT_LIGHT_REFERENCE_ROOT}"
		NANBUSTER_COMPUTE_DIRECT_LIGHT_OUTPUT_ROOT="${NANBUSTER_COMPUTE_DIRECT_LIGHT_OUTPUT_ROOT}"
)

add_dependencies(Application.ScopedShaderPatchService.Tests NaNBuster.GeneratedShader)

add_test(NAME Application.ScopedShaderPatchService COMMAND Application.ScopedShaderPatchService.Tests)
