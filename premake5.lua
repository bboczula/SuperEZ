-- premake5.lua

-- Global Variables
LOCATION_DIRECTORY_NAME = "build"

-- Workspace
workspace "SuperEZ"
    configurations { "Debug", "Editor", "Release", "Final" }
	architecture "x86_64"
	system "Windows"
	location(LOCATION_DIRECTORY_NAME)
	project "ImGui"
	project "Engine"
	project "Game"
	
project "ImGui"
	kind "StaticLib"
	language "C++"
	cppdialect "C++17"
	targetdir "bin/%{cfg.buildcfg}/bin"
	files
	{
        "source/externals/imgui/*.h",
        "source/externals/imgui/*.cpp",
        "source/externals/imgui/backends/imgui_impl_dx12.cpp",
        "source/externals/imgui/backends/imgui_impl_win32.cpp"
    }
	includedirs
	{
		"source/externals/imgui",
		"source/externals/imgui/backends"
	}
	filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

	filter "configurations:Editor"
		runtime "Debug"
		symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

project "GoogleTest"
	kind "StaticLib"
	language "C++"
	cppdialect "C++17"
	targetdir "bin/%{cfg.buildcfg}"
	files
	{
		"source/externals/googletest/googletest/src/**.h",
		"source/externals/googletest/googletest/src/**.cc"
	}
	includedirs
	{
		"source/externals/googletest/googletest/include",
		"source/externals/googletest/googletest" -- For file src/gtest-internal-inl.h
	}
	filter "configurations:Debug"
		defines "DEBUG"
		runtime "Debug"
		symbols "on"
	filter "configurations:Editor"
		defines { "DEBUG", "IS_EDITOR" }
		runtime "Debug"
		symbols "on"
	filter "configurations:PreRelease"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
	filter "configurations:Release"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
	filter "system:Windows"
		buildoptions {
			"-GS", "-W4", "-WX", "-wd4251", "-wd4275", "-nologo", "-J",
			"-D_UNICODE", "-DUNICODE", "-DWIN32", "-D_WIN32",
			"-EHs-c-", "-D_HAS_EXCEPTIONS=0", "-GR-", "-wd4702", "-utf-8"
		}
		defines {
			"GTEST_OS_WINDOWS"
		}
		
project "UnitTest"
	kind "ConsoleApp"
	cppdialect "C++17"
	files
	{
		"source/tests/**.h",
		"source/tests/**.cpp"
	}
	includedirs
	{
		"source/externals/googletest/googletest/include"
	}
	links { "GoogleTest", "Engine" }
	filter "configurations:Debug"
		defines "DEBUG"
		runtime "Debug"
		symbols "on"
	filter "configurations:Editor"
		defines { "DEBUG", "IS_EDITOR" }
		runtime "Debug"
		symbols "on"
	filter "configurations:PreRelease"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
	filter "configurations:Release"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
		
project "Engine"
    kind "StaticLib"
    language "C++"
	cppdialect "C++20"
	location(LOCATION_DIRECTORY_NAME)
    targetdir "bin/%{cfg.buildcfg}"
	includedirs
	{
		"source/externals/d3dx12",
		"source/externals/SimpleMath",
		"source/externals/PixEvents/include",
		"source/externals/AssetSuite/inc",
		"source/externals/imgui",
		"source/externals/imgui/backends",
		"source/externals/TinyXML2",
		"source/externals/tracy/public"
	}
	libdirs
	{
		"source/externals/PixEvents/lib",
		"source/externals/AssetSuite/lib"
	}
    files
	{
		"source/engine/**.h",
		"source/engine/**.cpp",
		"source/engine/renderer/shaders/**.hlsl",
		"source/externals/TinyXML2/tinyxml2.h",
		"source/externals/TinyXML2/tinyxml2.cpp",
		"source/externals/tracy/public/TracyClient.cpp" -- Empty unless TRACY_ENABLE is defined
	}
	buildcommands
	{
		"{COPYFILE} %[%{!wks.location}../source/externals/AssetSuite/bin/assetsuite_r.dll] %[%{!cfg.targetdir}]"
	}
	links
	{
		"ImGui"
	}
	symbolspath '$(OutDir)$(TargetName).pdb'
	filter "configurations:Final"
		defines { "FINAL" }
		buildcommands
		{
			"{COPYFILE} %[%{!wks.location}../source/engine/renderer/shaders/**.hlsl] %[%{!cfg.targetdir}]",
			"{COPYFILE} %[%{!wks.location}../source/externals/AssetSuite/bin/assetsuite_r.dll] %[%{!cfg.targetdir}]"
		} -- Runs before the compilation
		links
		{
			"assetsuite_r.lib"
		}
		buildoutputs { "%{cfg.targetdir}/.timestamp" } -- Technically creates a dummy file to track execution, but I've never found this file
	filter "configurations:Debug"
		defines { "DEBUG" }
		runtime "Debug"
		buildcommands
		{
			"{COPYFILE} %[%{!wks.location}../source/engine/renderer/shaders/**.hlsl] %[%{!cfg.targetdir}]", -- Copy shaders
			"{COPYFILE} %[%{!wks.location}../source/externals/PixEvents/bin/**.dll] %[%{!cfg.targetdir}]", -- This really only applies to Debug builds
			"{COPYFILE} %[%{!wks.location}../source/externals/AssetSuite/bin/assetsuite_d.dll] %[%{!cfg.targetdir}]" -- Copy AssetSuite DLL
		}
		buildoutputs
		{
			"%{!cfg.targetdir}/WinPixEventRuntime.dll"  -- Technically creates a dummy file to track execution, but I've never found this file
		}
		buildmessage("Copying the PIX Event runtime...")
		links
		{
			"WinPixEventRuntime.lib",
			"assetsuite_d.lib"
		}
	filter "configurations:Editor"
		defines { "DEBUG", "IS_EDITOR", "TRACY_ENABLE" } -- Tracy profiling, Editor only
		runtime "Debug"
		symbols "on"
		editandcontinue "Off" -- Tracy zones need __LINE__ as a constant, which /ZI breaks
		buildcommands
		{
			"{COPYFILE} %[%{!wks.location}../source/engine/renderer/shaders/**.hlsl] %[%{!cfg.targetdir}]",
			"{COPYFILE} %[%{!wks.location}../source/externals/PixEvents/bin/**.dll] %[%{!cfg.targetdir}]",
			"{COPYFILE} %[%{!wks.location}../source/externals/AssetSuite/bin/assetsuite_r.dll] %[%{!cfg.targetdir}]", -- AssetSuite 2.0 passes no STL types, so the optimized DLL works with the Debug runtime
			"{COPYDIR} %[%{!wks.location}../bin/Debug/assets] %[%{!cfg.targetdir}/assets]"
		}
		buildoutputs
		{
			"%{!cfg.targetdir}/WinPixEventRuntime.dll"
		}
		buildmessage("Copying the PIX Event runtime...")
		links
		{
			"WinPixEventRuntime.lib",
			"assetsuite_r.lib"
		}
	filter "configurations:PreRelease"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
	filter "configurations:Release"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
		buildcommands
		{
			"{COPYFILE} %[%{!wks.location}../source/engine/renderer/shaders/**.hlsl] %[%{!cfg.targetdir}]",
			"{COPYFILE} %[%{!wks.location}../source/externals/AssetSuite/bin/assetsuite_r.dll] %[%{!cfg.targetdir}]"
		} -- Runs before the compilation
		buildoutputs { "%{cfg.targetdir}/.timestamp" } -- This will trigger buildcommands all the time
		links
		{
			"assetsuite_r.lib"
		}
	filter("files:**.hlsl")
		flags("ExcludeFromBuild")
	
project "Game"
    kind "ConsoleApp"
    language "C++"
	cppdialect "C++20"
	location(LOCATION_DIRECTORY_NAME)
    targetdir "bin/%{cfg.buildcfg}"
	debugdir "bin/%{cfg.buildcfg}"
	links
	{
		"Engine"
	}
    files {
		"source/game/**.h", "source/game/**.cpp"
	}
	filter "configurations:Debug"
		defines "DEBUG"
		runtime "Debug"
		symbols "on"
	filter "configurations:Editor"
		defines { "DEBUG", "IS_EDITOR" }
		runtime "Debug"
		symbols "on"
	filter "configurations:PreRelease"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
	filter "configurations:Release"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
project "SceneViewer"
	kind "ConsoleApp"
    language "C++"
	cppdialect "C++20"
	location(LOCATION_DIRECTORY_NAME)
    targetdir "bin/%{cfg.buildcfg}"
	debugdir "bin/%{cfg.buildcfg}"
	links
	{
		"Engine"
	}
    files {
		"source/sceneviewer/**.h", "source/sceneviewer/**.cpp"
	}
	filter "configurations:Debug"
		defines "DEBUG"
		runtime "Debug"
		symbols "on"
	filter "configurations:Editor"
		defines { "DEBUG", "IS_EDITOR" }
		runtime "Debug"
		symbols "on"
	filter "configurations:PreRelease"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
	filter "configurations:Release"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"

project "Memory"
	kind "ConsoleApp"
    language "C++"
	cppdialect "C++20"
	location(LOCATION_DIRECTORY_NAME)
    targetdir "bin/%{cfg.buildcfg}"
	debugdir "bin/%{cfg.buildcfg}"
	links
	{
		"Engine"
	}
    files {
		"source/memory/**.h", "source/memory/**.cpp"
	}
	filter "configurations:Debug"
		defines "DEBUG"
		runtime "Debug"
		symbols "on"
	filter "configurations:Editor"
		defines { "DEBUG", "IS_EDITOR" }
		runtime "Debug"
		symbols "on"
	filter "configurations:PreRelease"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
	filter "configurations:Release"
		defines "NDEBUG"
		runtime "Release"
		optimize "on"
