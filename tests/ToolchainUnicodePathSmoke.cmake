if(NOT DEFINED TEST_ROOT OR NOT DEFINED SOURCE_DIR)
    message(FATAL_ERROR "TEST_ROOT and SOURCE_DIR are required")
endif()

set(WORK "${TEST_ROOT}/IrrCry Export & Tools ü α")
set(ASSET_DIR "${WORK}/Asset Library ä")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${ASSET_DIR}")

function(run_checked LABEL PROGRAM)
    execute_process(
        COMMAND "${PROGRAM}" ${ARGN}
        RESULT_VARIABLE RESULT
        OUTPUT_VARIABLE STDOUT
        ERROR_VARIABLE STDERR
        ENCODING UTF-8
    )
    if(NOT RESULT EQUAL 0)
        message(FATAL_ERROR "${LABEL} failed (exit=${RESULT})\nstdout:\n${STDOUT}\nstderr:\n${STDERR}")
    endif()
endfunction()

# Asset import, inspection, packing, indexing, extraction and recursive checking.
set(RAW_INPUT "${WORK}/Raw Mesh ä & Source.obj")
set(ASSET_FILE "${ASSET_DIR}/Raw Mesh ä.easset")
set(ASSET_COPY "${WORK}/Extracted Mesh ä.easset")
set(ARCHIVE "${WORK}/Content Bundle α.epak")
file(WRITE "${RAW_INPUT}" "# IrrCry unicode path smoke\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n")
run_checked("Asset pipeline create" "${ASSET_PIPELINE}" create "${RAW_INPUT}" "${ASSET_FILE}" mesh "12345678-1234-4234-9234-123456789abc")
run_checked("Asset pipeline inspect" "${ASSET_PIPELINE}" inspect "${ASSET_FILE}")
run_checked("Asset pipeline pack" "${ASSET_PIPELINE}" pack "${ARCHIVE}" "${ASSET_FILE}")
run_checked("Asset pipeline list" "${ASSET_PIPELINE}" list "${ARCHIVE}")
run_checked("Asset pipeline extract" "${ASSET_PIPELINE}" extract "${ARCHIVE}" "path:Raw Mesh ä.easset" "${ASSET_COPY}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${ASSET_FILE}" "${ASSET_COPY}" RESULT_VARIABLE CMP_RESULT)
if(NOT CMP_RESULT EQUAL 0)
    message(FATAL_ERROR "Extracted EAsset differs from source EAsset")
endif()
run_checked("Asset check" "${ASSET_CHECK}" "${ASSET_DIR}")
run_checked("Pak builder" "${PAK_BUILDER}" --output "${WORK}/Pak Builder β.epak" --root "${ASSET_DIR}" --input "${ASSET_FILE}")

# FlowGraph compiler and shader/material compiler.
set(GRAPH_INPUT "${WORK}/Empty Graph & ü.graph.xml")
file(WRITE "${GRAPH_INPUT}" "<FlowGraph version=\"2\"><Nodes></Nodes><Links></Links></FlowGraph>\n")
run_checked("Graph compiler" "${GRAPH_COMPILER}" "${GRAPH_INPUT}" "${WORK}/Compiled Graph ü.icgr")
run_checked("Material compiler" "${MATERIAL_COMPILER}" "${SOURCE_DIR}/examples/rev6_sample/Shaders/Wave.eshader" "${WORK}/Shader Cache ä.easset")

# Authoring-level cook, inspect and decompile path coverage.
set(LEVEL_INPUT "${WORK}/Test Level ü.elevel")
set(LEVEL_BIN "${WORK}/Cooked Level β.elbin")
set(LEVEL_OUTPUT "${WORK}/Roundtrip Level ä.elevel")
file(WRITE "${LEVEL_INPUT}" "{\n  \"format\": \"irrcry.elevel\",\n  \"version\": 1,\n  \"levelGuid\": \"b7b7fbd9-41e2-4d3c-9f4f-2e12aa345678\",\n  \"name\": \"Unicode Test Level\",\n  \"mode\": \"3d\",\n  \"sectorSize\": 64,\n  \"entities\": [],\n  \"tilemaps\": [],\n  \"events\": []\n}\n")
run_checked("Level cooker cook" "${LEVEL_COOKER}" cook "${LEVEL_INPUT}" "${LEVEL_BIN}")
run_checked("Level cooker inspect" "${LEVEL_COOKER}" inspect "${LEVEL_BIN}")
run_checked("Level cooker decompile" "${LEVEL_COOKER}" decompile "${LEVEL_BIN}" "${LEVEL_OUTPUT}")

# Geometry/HLOD bakers consume inputs and write generated assets under Unicode paths.
set(OBJ_INPUT "${SOURCE_DIR}/examples/rev9_virtual_geometry/qem_grid.obj")
run_checked("Virtual geometry baker" "${VG_BAKER}" "${OBJ_INPUT}" "${WORK}/Virtual Geometry β.easset" --lod-ratios 0.5,0.25)
run_checked("HLOD baker" "${HLOD_BAKER}" --output "${WORK}/HLOD Proxy ä.easset" --atlas-output "${WORK}/HLOD Atlas ü.easset" --input "${OBJ_INPUT}")

message(STATUS "All editor toolchain Unicode-path smoke checks passed: ${WORK}")
