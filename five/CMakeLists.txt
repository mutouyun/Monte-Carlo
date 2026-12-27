cmake_minimum_required(VERSION 3.20)
project(five LANGUAGES CXX)

# P0 one-stop build entry for the legacy core library (include/five.h + src/)
# and the headless P0 tools. The legacy Qt/GDI UI build files under build/ and
# flat_white*/ are kept untouched; see docs/p0-baseline/README.md.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(FIVE_BUILD_P0_TOOLS "Build P0 headless driver, benchmark and contrast tests" ON)
option(FIVE_BUILD_P1_CORE "Build five_core/five_search P1 targets and tests" ON)
option(FIVE_BUILD_P2_SERVICE "Build P2 service/protocol/classic MCTS/legacy adapter and tests" OFF)
option(FIVE_BUILD_TRAINING_TOOLS "Build offline P4A training data generator (not a runtime dependency)" OFF)
option(FIVE_BUILD_ONNXRUNTIME "Build optional P4A A3 ONNX Runtime CPU inference/evaluator targets" OFF)
set(FIVE_ONNXRUNTIME_ROOT "" CACHE PATH "External ONNX Runtime C++ SDK root (include/, lib/, bin/)")
set(FIVE_ONNXRUNTIME_MODEL_DIR "" CACHE PATH "External T0 model directory containing manifest.json + model.onnx")
set(FIVE_A3_PARITY_FIXTURE "" CACHE FILEPATH "Optional C++ vs Python ORT parity fixture JSON")
set(FIVE_BUILD_PRESET "custom" CACHE STRING "Preset name recorded in five.bench/1 metadata")

set(FIVE_BIN_DIR "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${FIVE_BIN_DIR}")

find_package(Threads REQUIRED)
enable_testing()

# Build/source metadata for five_core_bench (five.bench/1 self-describing archive).
find_package(Git QUIET)
set(FIVE_GIT_COMMIT "unknown")
set(FIVE_GIT_SHORT "unknown")
set(FIVE_GIT_BRANCH "unknown")
set(FIVE_GIT_DIRTY "unknown")
if(GIT_FOUND)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse HEAD
    OUTPUT_VARIABLE _five_commit OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r1)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse --short HEAD
    OUTPUT_VARIABLE _five_short OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r2)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" rev-parse --abbrev-ref HEAD
    OUTPUT_VARIABLE _five_branch OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r3)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${CMAKE_CURRENT_SOURCE_DIR}" status --porcelain --untracked-files=no
    OUTPUT_VARIABLE _five_status OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _five_r4)
  if(_five_r1 EQUAL 0 AND NOT _five_commit STREQUAL "")
    set(FIVE_GIT_COMMIT "${_five_commit}")
  endif()
  if(_five_r2 EQUAL 0 AND NOT _five_short STREQUAL "")
    set(FIVE_GIT_SHORT "${_five_short}")
  endif()
  if(_five_r3 EQUAL 0 AND NOT _five_branch STREQUAL "")
    set(FIVE_GIT_BRANCH "${_five_branch}")
  endif()
  if(_five_r4 EQUAL 0)
    if(_five_status STREQUAL "")
      set(FIVE_GIT_DIRTY "false")
    else()
      set(FIVE_GIT_DIRTY "true")
    endif()
  endif()
endif()
set(FIVE_NINJA_VERSION "n/a")
if(CMAKE_MAKE_PROGRAM)
  get_filename_component(_five_make_name "${CMAKE_MAKE_PROGRAM}" NAME)
  if(_five_make_name MATCHES "ninja")
    execute_process(COMMAND "${CMAKE_MAKE_PROGRAM}" --version
      OUTPUT_VARIABLE FIVE_NINJA_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endif()
endif()
if(FIVE_NINJA_VERSION STREQUAL "")
  set(FIVE_NINJA_VERSION "unknown")
endif()
set(FIVE_COMPILER_STRING "${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
if(NOT FIVE_GIT_DIRTY MATCHES "^(true|false)$")
  set(FIVE_GIT_DIRTY "true")
endif()
if(MSVC)
  set(FIVE_BUILD_FLAGS_STRING "/W3 /utf-8")
else()
  set(FIVE_BUILD_FLAGS_STRING "-Wall -Wextra")
endif()

if(FIVE_BUILD_P2_SERVICE AND NOT FIVE_BUILD_P1_CORE)
  message(FATAL_ERROR "FIVE_BUILD_P2_SERVICE=ON requires FIVE_BUILD_P1_CORE=ON")
endif()

if(FIVE_BUILD_P2_SERVICE)
  # Old engine kept only as a P0 contrast reference (headless/bench links it so
  # the archived P0 behavior stays reproducible). The public `five` target is
  # the P2 legacy adapter over five_core/five_search (no rule duplication).
  add_library(five_legacy_old STATIC src/five.cpp)
  target_include_directories(five_legacy_old
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_definitions(five_legacy_old PUBLIC FIVESHARED_EXPORT=)
  target_link_libraries(five_legacy_old PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(five_legacy_old PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_legacy_old PRIVATE -Wall -Wextra)
  endif()
endif()

if(FIVE_BUILD_P2_SERVICE)
  add_library(five SHARED src/legacy/five_adapter.cpp)
  target_include_directories(five
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_definitions(five PRIVATE __FIVE_LIBRARY__)
  target_link_libraries(five PRIVATE five_core five_search Threads::Threads)
else()
  add_library(five SHARED src/five.cpp)
  target_include_directories(five
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_definitions(five PRIVATE __FIVE_LIBRARY__)
  target_link_libraries(five PRIVATE Threads::Threads)
endif()
if(MSVC)
  target_compile_options(five PRIVATE /W3 /utf-8)
else()
  target_compile_options(five PRIVATE -Wall -Wextra)
endif()

if(FIVE_BUILD_P0_TOOLS)
  set(_five_p0_engine five)
  if(FIVE_BUILD_P2_SERVICE)
    set(_five_p0_engine five_legacy_old)
  endif()
  # Headless driver / smoke CLI (public C API only).
  add_executable(five_headless tools/five_headless.cpp)
  target_link_libraries(five_headless PRIVATE ${_five_p0_engine})

  # Benchmark harness (public C API + process sampling).
  add_executable(five_bench tools/five_bench.cpp)
  target_link_libraries(five_bench PRIVATE ${_five_p0_engine})
  if(WIN32)
    target_link_libraries(five_bench PRIVATE psapi)
  endif()

  # Legacy-behavior contrast tests. Includes src/five.cpp directly so the
  # anonymous-namespace helpers can be checked; must not link the shared lib.
  add_executable(five_old_behavior_test tests/old_behavior_test.cpp)
  target_include_directories(five_old_behavior_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_definitions(five_old_behavior_test PRIVATE __FIVE_LIBRARY__)
  target_link_libraries(five_old_behavior_test PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(five_headless PRIVATE /W3 /utf-8)
    target_compile_options(five_bench PRIVATE /W3 /utf-8)
    target_compile_options(five_old_behavior_test PRIVATE /W3 /utf-8)
  endif()

  add_test(NAME p0.headless_smoke
    COMMAND five_headless smoke --timeout 0 --moves 2)
  add_test(NAME p0.old_behavior COMMAND five_old_behavior_test)
  set_tests_properties(p0.headless_smoke p0.old_behavior PROPERTIES TIMEOUT 180)
endif()

if(FIVE_BUILD_P1_CORE)
  add_library(five_core STATIC
    src/core/sha256.cpp
    src/core/geometry.cpp
    src/core/position.cpp
    src/core/rule_config.cpp
    src/core/freestyle_ruleset.cpp
    src/core/rule_plugin.cpp
    src/core/encoding.cpp
    src/core/game.cpp
    src/core/game_record.cpp)
  target_include_directories(five_core
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_features(five_core PUBLIC cxx_std_17)
  target_link_libraries(five_core PUBLIC Threads::Threads)

  add_library(five_search STATIC
    src/search/search_config.cpp
    src/search/mocks.cpp
    src/search/classic_mcts.cpp
    src/search/engine_registry.cpp
    src/search/onnx_evaluator.cpp)
  target_include_directories(five_search
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_link_libraries(five_search PUBLIC five_core)

  if(MSVC)
    target_compile_options(five_core PRIVATE /W3 /utf-8)
    target_compile_options(five_search PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_core PRIVATE -Wall -Wextra)
    target_compile_options(five_search PRIVATE -Wall -Wextra)
  endif()
  if(FIVE_BUILD_P2_SERVICE)
    set_target_properties(five_core five_search PROPERTIES POSITION_INDEPENDENT_CODE ON)
  endif()

  add_executable(five_core_cli tools/five_core_cli.cpp)
  target_link_libraries(five_core_cli PRIVATE five_core)

  add_executable(five_core_bench tools/five_core_bench.cpp)
  target_link_libraries(five_core_bench PRIVATE five_core)
  target_compile_definitions(five_core_bench PRIVATE
    "FIVE_GIT_COMMIT=\"${FIVE_GIT_COMMIT}\""
    "FIVE_GIT_SHORT=\"${FIVE_GIT_SHORT}\""
    "FIVE_GIT_BRANCH=\"${FIVE_GIT_BRANCH}\""
    "FIVE_GIT_DIRTY=${FIVE_GIT_DIRTY}"
    "FIVE_BUILD_PRESET=\"${FIVE_BUILD_PRESET}\""
    "FIVE_BUILD_TYPE=\"${CMAKE_BUILD_TYPE}\""
    "FIVE_COMPILER=\"${FIVE_COMPILER_STRING}\""
    "FIVE_CMAKE_VERSION=\"${CMAKE_VERSION}\""
    "FIVE_NINJA_VERSION=\"${FIVE_NINJA_VERSION}\""
    "FIVE_BUILD_FLAGS=\"${FIVE_BUILD_FLAGS_STRING}\"")
  if(MSVC)
    target_compile_options(five_core_cli PRIVATE /W3 /utf-8)
    target_compile_options(five_core_bench PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_core_cli PRIVATE -Wall -Wextra)
    target_compile_options(five_core_bench PRIVATE -Wall -Wextra)
  endif()

  # P1 tests (stable CTest names for QA gate filters: rules / property / golden / contract / legacy).
  add_executable(five_core_rules_test tests/core_rules_test.cpp)
  add_executable(five_core_config_test tests/core_config_test.cpp)
  add_executable(five_core_golden_test tests/core_golden_test.cpp)
  add_executable(five_core_property_test tests/core_property_test.cpp)
  add_executable(five_core_contract_test tests/core_contract_test.cpp)
  add_executable(five_encoding_test tests/encoding_test.cpp)
  add_executable(five_search_contract_test tests/search_contract_test.cpp)
  add_executable(five_onnx_evaluator_test tests/onnx_evaluator_test.cpp)
  foreach(_five_test_target
      five_core_rules_test five_core_config_test five_core_golden_test
      five_core_property_test five_core_contract_test five_encoding_test
      five_search_contract_test five_onnx_evaluator_test)
    target_include_directories(${_five_test_target} PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests"
      "${CMAKE_CURRENT_SOURCE_DIR}/include")
    if(MSVC)
      target_compile_options(${_five_test_target} PRIVATE /W3 /utf-8)
    else()
      target_compile_options(${_five_test_target} PRIVATE -Wall -Wextra)
    endif()
  endforeach()
  target_link_libraries(five_core_rules_test PRIVATE five_core)
  target_link_libraries(five_core_config_test PRIVATE five_core)
  target_link_libraries(five_core_golden_test PRIVATE five_core)
  target_link_libraries(five_core_property_test PRIVATE five_core)
  target_link_libraries(five_core_contract_test PRIVATE five_core)
  target_link_libraries(five_encoding_test PRIVATE five_core)
  target_link_libraries(five_search_contract_test PRIVATE five_search)
  target_link_libraries(five_onnx_evaluator_test PRIVATE five_search)
  target_include_directories(five_onnx_evaluator_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

  add_test(NAME rules.units COMMAND five_core_rules_test)
  add_test(NAME rules.config COMMAND five_core_config_test)
  add_test(NAME rules.golden_cases COMMAND five_core_golden_test)
  add_test(NAME rules.golden_encoding COMMAND five_encoding_test)
  add_test(NAME rules.property_random COMMAND five_core_property_test)
  add_test(NAME rules.contract_plugin COMMAND five_core_contract_test)
  add_test(NAME search.contract_mock COMMAND five_search_contract_test)
  add_test(NAME search.onnx_evaluator_contract COMMAND five_onnx_evaluator_test)
  add_test(NAME rules.cli_selfplay COMMAND five_core_cli selfplay --games 20 --seed 20261227)
  if(FIVE_BUILD_P2_SERVICE)
    # legacy.five_api_smoke is bound to the P2 adapter smoke test below.
  elseif(TARGET five_headless)
    add_test(NAME legacy.five_api_smoke COMMAND five_headless smoke --timeout 0 --moves 1)
  endif()
  set_tests_properties(rules.units rules.config rules.golden_cases rules.golden_encoding
    rules.property_random rules.contract_plugin search.contract_mock search.onnx_evaluator_contract rules.cli_selfplay
    PROPERTIES TIMEOUT 180)
  if(NOT FIVE_BUILD_P2_SERVICE AND TARGET five_headless)
    set_tests_properties(legacy.five_api_smoke PROPERTIES TIMEOUT 60)
  endif()
endif()

if(FIVE_BUILD_P2_SERVICE)
  add_library(five_service STATIC
    src/service/model_registry.cpp
    src/service/search_resolution.cpp
    src/service/game_service.cpp
    src/service/ws_server.cpp)
  target_include_directories(five_service
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_link_libraries(five_service PUBLIC five_search five_core Threads::Threads)
  if(WIN32)
    target_link_libraries(five_service PUBLIC ws2_32)
  endif()
  if(MSVC)
    target_compile_options(five_service PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_service PRIVATE -Wall -Wextra)
  endif()

  add_executable(five_server tools/five_server.cpp)
  target_link_libraries(five_server PRIVATE five_service)
  if(MSVC)
    target_compile_options(five_server PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_server PRIVATE -Wall -Wextra)
  endif()

  add_executable(five_p2_bench tools/five_p2_bench.cpp)
  target_link_libraries(five_p2_bench PRIVATE five_service)
  target_include_directories(five_p2_bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_definitions(five_p2_bench PRIVATE
    "FIVE_GIT_COMMIT=\"${FIVE_GIT_COMMIT}\""
    "FIVE_GIT_SHORT=\"${FIVE_GIT_SHORT}\""
    "FIVE_GIT_BRANCH=\"${FIVE_GIT_BRANCH}\""
    "FIVE_GIT_DIRTY=${FIVE_GIT_DIRTY}"
    "FIVE_BUILD_PRESET=\"${FIVE_BUILD_PRESET}\""
    "FIVE_BUILD_TYPE=\"${CMAKE_BUILD_TYPE}\""
    "FIVE_COMPILER=\"${FIVE_COMPILER_STRING}\""
    "FIVE_CMAKE_VERSION=\"${CMAKE_VERSION}\""
    "FIVE_NINJA_VERSION=\"${FIVE_NINJA_VERSION}\""
    "FIVE_BUILD_FLAGS=\"${FIVE_BUILD_FLAGS_STRING}\"")
  if(WIN32)
    target_link_libraries(five_p2_bench PRIVATE psapi)
  endif()
  if(MSVC)
    target_compile_options(five_p2_bench PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_p2_bench PRIVATE -Wall -Wextra)
  endif()

  add_executable(five_classic_mcts_test tests/classic_mcts_test.cpp)
  add_executable(five_service_protocol_test tests/service_protocol_test.cpp)
  add_executable(five_service_concurrency_test tests/service_concurrency_test.cpp)
  add_executable(five_legacy_adapter_test tests/legacy_adapter_test.cpp)
  target_link_libraries(five_classic_mcts_test PRIVATE five_service)
  target_link_libraries(five_service_protocol_test PRIVATE five_service)
  target_link_libraries(five_service_concurrency_test PRIVATE five_service)
  target_link_libraries(five_legacy_adapter_test PRIVATE five)
  foreach(_five_p2_test_target
      five_classic_mcts_test five_service_protocol_test five_service_concurrency_test)
    target_include_directories(${_five_p2_test_target} PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests"
      "${CMAKE_CURRENT_SOURCE_DIR}/include"
      "${CMAKE_CURRENT_SOURCE_DIR}/src")
    if(MSVC)
      target_compile_options(${_five_p2_test_target} PRIVATE /W3 /utf-8)
    else()
      target_compile_options(${_five_p2_test_target} PRIVATE -Wall -Wextra)
    endif()
  endforeach()
  if(MSVC)
    target_compile_options(five_legacy_adapter_test PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_legacy_adapter_test PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME p2.classic_mcts COMMAND five_classic_mcts_test)
  add_test(NAME p2.service_protocol COMMAND five_service_protocol_test)
  add_test(NAME p2.service_concurrency COMMAND five_service_concurrency_test)
  add_test(NAME legacy.five_api_smoke COMMAND five_legacy_adapter_test)
  set_tests_properties(p2.classic_mcts p2.service_protocol p2.service_concurrency
    PROPERTIES TIMEOUT 300)
  set_tests_properties(legacy.five_api_smoke PROPERTIES TIMEOUT 90)

  if(WIN32)
    add_executable(five_ws_e2e_test tests/ws_e2e_test.cpp)
    target_link_libraries(five_ws_e2e_test PRIVATE five_service ws2_32)
    target_include_directories(five_ws_e2e_test PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/tests"
      "${CMAKE_CURRENT_SOURCE_DIR}/include"
      "${CMAKE_CURRENT_SOURCE_DIR}/src")
    if(MSVC)
      target_compile_options(five_ws_e2e_test PRIVATE /W3 /utf-8)
    else()
      target_compile_options(five_ws_e2e_test PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME p2.ws_e2e COMMAND five_ws_e2e_test)
    set_tests_properties(p2.ws_e2e PROPERTIES TIMEOUT 90)
  endif()

  find_program(FIVE_NODE_EXECUTABLE NAMES node node.exe)
  if(FIVE_NODE_EXECUTABLE)
    add_test(NAME protocol.canonical_fixtures
      COMMAND "${FIVE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/protocol/validate-fixtures.mjs"
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/protocol/fixtures/v1/server-session.ndjson")
      add_test(NAME protocol.server_session_schema
        COMMAND "${FIVE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/protocol/validate-ndjson.mjs"
                "${CMAKE_CURRENT_SOURCE_DIR}/protocol/fixtures/v1/server-session.ndjson" --allow-unknown-events
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    set_tests_properties(protocol.canonical_fixtures PROPERTIES TIMEOUT 60)
    if(TEST protocol.server_session_schema)
      set_tests_properties(protocol.server_session_schema PROPERTIES TIMEOUT 60)
    endif()
    if(TARGET five_server)
      add_test(NAME p3.stdio_gateway
        COMMAND "${FIVE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/protocol/stdio-gateway-smoke.mjs"
                "$<TARGET_FILE:five_server>")
      set_tests_properties(p3.stdio_gateway PROPERTIES TIMEOUT 60)
    endif()
  endif()
endif()

if(FIVE_BUILD_TRAINING_TOOLS)
  if(NOT FIVE_BUILD_P1_CORE)
    message(FATAL_ERROR "FIVE_BUILD_TRAINING_TOOLS=ON requires FIVE_BUILD_P1_CORE=ON")
  endif()
  # Offline P4A A1 teacher data generator. Depends on five_core/five_search
  # only; it is not linked into five_service/five or any runtime target.
  add_executable(five_train_gen tools/five_train_gen.cpp)
  target_include_directories(five_train_gen PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_link_libraries(five_train_gen PRIVATE five_search five_core Threads::Threads)
  if(FIVE_GIT_DIRTY STREQUAL "true")
    set(_five_training_dirty 1)
  else()
    set(_five_training_dirty 0)
  endif()
  target_compile_definitions(five_train_gen PRIVATE
    "FIVE_TRAIN_GIT_COMMIT=\"${FIVE_GIT_COMMIT}\""
    "FIVE_TRAIN_GIT_DIRTY=${_five_training_dirty}")
  if(MSVC)
    target_compile_options(five_train_gen PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_train_gen PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME training.train_gen_smoke
    COMMAND five_train_gen --out "${CMAKE_BINARY_DIR}/train-smoke"
            --games 1 --simulations 16 --seed 20261227
            --created-at 2026-12-27T00:00:00Z)
  set_tests_properties(training.train_gen_smoke PROPERTIES TIMEOUT 120)
  find_program(FIVE_NODE_EXECUTABLE NAMES node node.exe)
  if(FIVE_NODE_EXECUTABLE)
    add_test(NAME training.trace_contract_smoke
      COMMAND "${FIVE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/training-trace-contract-check.mjs"
              "${CMAKE_BINARY_DIR}/train-smoke")
    set_tests_properties(training.trace_contract_smoke PROPERTIES
      DEPENDS training.train_gen_smoke TIMEOUT 60)
    add_test(NAME training.shard_merge_smoke
      COMMAND "${FIVE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/training-shard-merge-smoke.mjs"
              "$<TARGET_FILE:five_train_gen>" "${CMAKE_BINARY_DIR}/train-shard-smoke")
    set_tests_properties(training.shard_merge_smoke PROPERTIES
      DEPENDS training.train_gen_smoke TIMEOUT 60)
  endif()
endif()

if(FIVE_BUILD_ONNXRUNTIME)
  if(NOT FIVE_BUILD_P1_CORE OR NOT FIVE_BUILD_P2_SERVICE)
    message(FATAL_ERROR "FIVE_BUILD_ONNXRUNTIME=ON requires FIVE_BUILD_P1_CORE=ON and FIVE_BUILD_P2_SERVICE=ON")
  endif()
  if(FIVE_ONNXRUNTIME_ROOT STREQUAL "" OR NOT EXISTS "${FIVE_ONNXRUNTIME_ROOT}/include/onnxruntime_cxx_api.h")
    message(FATAL_ERROR "FIVE_ONNXRUNTIME_ROOT must point to the ONNX Runtime C++ SDK (include/onnxruntime_cxx_api.h)")
  endif()
  if(WIN32)
    set(_five_ort_library "${FIVE_ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
    set(_five_ort_runtime "${FIVE_ONNXRUNTIME_ROOT}/bin/onnxruntime.dll")
  elseif(APPLE)
    set(_five_ort_library "${FIVE_ONNXRUNTIME_ROOT}/lib/libonnxruntime.dylib")
    set(_five_ort_runtime "${_five_ort_library}")
  else()
    set(_five_ort_library "${FIVE_ONNXRUNTIME_ROOT}/lib/libonnxruntime.so")
    set(_five_ort_runtime "${_five_ort_library}")
  endif()
  if(NOT EXISTS "${_five_ort_library}")
    message(FATAL_ERROR "ONNX Runtime library not found: ${_five_ort_library}")
  endif()

  add_library(five_onnx STATIC
    src/search/onnx_runtime_backend.cpp
    src/service/onnx_model_loader.cpp)
  target_include_directories(five_onnx
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${FIVE_ONNXRUNTIME_ROOT}/include")
  target_link_libraries(five_onnx PUBLIC five_service five_search five_core Threads::Threads)
  if(MSVC)
    target_compile_options(five_onnx PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_onnx PRIVATE -Wall -Wextra)
  endif()

  if(FIVE_ONNXRUNTIME_MODEL_DIR STREQUAL "" OR NOT EXISTS "${FIVE_ONNXRUNTIME_MODEL_DIR}/manifest.json")
    message(FATAL_ERROR "FIVE_ONNXRUNTIME_MODEL_DIR must point to the T0 model dir (manifest.json + model.onnx)")
  endif()

  add_executable(five_onnx_inference_test tests/onnx_inference_test.cpp)
  target_include_directories(five_onnx_inference_test PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/tests"
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${FIVE_ONNXRUNTIME_ROOT}/include")
  target_link_libraries(five_onnx_inference_test PRIVATE five_onnx five_service five_search five_core Threads::Threads)
  target_compile_definitions(five_onnx_inference_test PRIVATE
    "FIVE_A3_MODEL_DIR=\"${FIVE_ONNXRUNTIME_MODEL_DIR}\"")
  if(NOT FIVE_A3_PARITY_FIXTURE STREQUAL "" AND EXISTS "${FIVE_A3_PARITY_FIXTURE}")
    target_compile_definitions(five_onnx_inference_test PRIVATE
      "FIVE_A3_PARITY_FIXTURE=\"${FIVE_A3_PARITY_FIXTURE}\"")
  endif()
  if(MSVC)
    target_compile_options(five_onnx_inference_test PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_onnx_inference_test PRIVATE -Wall -Wextra)
  endif()

  add_executable(five_onnx_bench tools/five_onnx_bench.cpp)
  target_include_directories(five_onnx_bench PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${FIVE_ONNXRUNTIME_ROOT}/include")
  target_link_libraries(five_onnx_bench PRIVATE five_onnx five_service five_search five_core Threads::Threads)
  if(MSVC)
    target_compile_options(five_onnx_bench PRIVATE /W3 /utf-8)
  else()
    target_compile_options(five_onnx_bench PRIVATE -Wall -Wextra)
  endif()

  foreach(_five_onnx_target five_onnx_inference_test five_onnx_bench)
    add_custom_command(TARGET ${_five_onnx_target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_five_ort_runtime}" "$<TARGET_FILE_DIR:${_five_onnx_target}>")
  endforeach()
  set(FIVE_ONNXRUNTIME_LIBRARY "${_five_ort_library}")
  target_link_libraries(five_onnx_inference_test PRIVATE "${_five_ort_library}")
  target_link_libraries(five_onnx_bench PRIVATE "${_five_ort_library}")
  add_test(NAME onnx.inference_contract COMMAND five_onnx_inference_test)
  set_tests_properties(onnx.inference_contract PROPERTIES TIMEOUT 180)
endif()
