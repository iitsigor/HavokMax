cmake_minimum_required(VERSION 3.5)

project(HavokMax VERSION 1.17)

set (HavokLibLibraryPath ../HavokLib)
set(CMAKE_CXX_STANDARD 17)
add_subdirectory(3rd_party/HavokLib ${HavokLibLibraryPath})
include(${PRECORE_SOURCE_DIR}/cmake/3dsmax.cmake)

build_target(
	NAME HavokMax
	TYPE SHARED
	SOURCES
		src/HavokExport.cpp
		src/QsController.cpp
		src/HavokImport.cpp
		src/HavokMax.cpp
		src/DllEntry.cpp
		src/HavokMax.rc
		${MAX_EX_DIR}/win/About.rc
	LINKS
		gdiplus bmm core havok-objects flt mesh maxutil maxscrpt paramblk2 geom MaxSDKTarget
	AUTHOR "Lukas Cone"
	DESCR "Havok 3DS Max Unofficial Plugin"
	START_YEAR 2016
	PROPERTIES
		SUFFIX .dlu
		${MaxProperties}
)

set_precore_sources(HavokMax directory_scanner)
