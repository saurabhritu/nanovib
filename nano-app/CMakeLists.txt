cmake_minimum_required(VERSION 3.28.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(nano_app LANGUAGES C)

target_sources(app PRIVATE
	src/main.c
	src/dsp_pipeline.c
	src/config_store.c
	src/ble_service.c
	src/status_leds.c
	src/aux_sensors.c
	src/mesh_service.c
)

# Optimize DSP hot path for speed while keeping -Os on the rest of Zephyr
set_source_files_properties(src/dsp_pipeline.c PROPERTIES COMPILE_OPTIONS "-O3")
