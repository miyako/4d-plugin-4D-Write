# Skia's headers and the skia-pack libraries are built with clang-cl; compile the plugin with
# the Visual Studio ClangCL toolset so both sides agree on the ABI.
set(CMAKE_GENERATOR_TOOLSET "ClangCL" CACHE STRING "Visual Studio platform toolset" FORCE)
