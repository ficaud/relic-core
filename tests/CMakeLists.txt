# SPDX-License-Identifier: GPL-3.0-or-later

# Allow this file to be used both as a standalone project
# (cmake -S tests -B tests/build) and as a subdirectory of the
# root dispatcher (cmake -S . -B build -DBUILD_TESTS=ON).
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.20.0)
    project(relic-core-tests LANGUAGES C CXX)
    enable_testing()
endif()

# ---------------------------------------------------------------------------
# Google Test (from system packages)
# ---------------------------------------------------------------------------
find_package(GTest REQUIRED)

# ---------------------------------------------------------------------------
# Code coverage (gcovr)
# ---------------------------------------------------------------------------
option(ENABLE_COVERAGE "Instrument tests with gcov and provide a 'coverage' target" OFF)
if(ENABLE_COVERAGE)
    add_compile_options(--coverage)
    add_link_options(--coverage)
endif()

# ---------------------------------------------------------------------------
# sss_ref — dsprenkels/sss (hazmat API) for cross-validation
# ---------------------------------------------------------------------------
set(SSS_REF_DIR         ${CMAKE_CURRENT_SOURCE_DIR}/../external/sss)
set(SSS_RANDOMBYTES_DIR ${SSS_REF_DIR}/randombytes)

# ---------------------------------------------------------------------------
# Source paths
# ---------------------------------------------------------------------------
set(SSS_SRC_DIR         ${CMAKE_CURRENT_SOURCE_DIR}/../src/sss)
set(QRCODE_SRC_DIR      ${CMAKE_CURRENT_SOURCE_DIR}/../src/qrcode)
set(SVG_SRC_DIR         ${CMAKE_CURRENT_SOURCE_DIR}/../src/svg)
set(COMPRESSION_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../src/compression)
set(QUIRC_DIR           ${CMAKE_CURRENT_SOURCE_DIR}/../external/quirc/lib)
set(ZXING_DIR           ${CMAKE_CURRENT_SOURCE_DIR}/../external/zxing-cpp/core/src)

# ---------------------------------------------------------------------------
# sss_test — Shamir + QR Code tests (combined executable)
# ---------------------------------------------------------------------------
add_executable(sss_test
    main.cpp
    test_sss.cpp
    test_qrcode.cpp
    mockup/sys_rand_stub.c                   # Linux stub for Zephyr's sys_rand_get()
    ${SSS_SRC_DIR}/sss.c                      # Our Shamir implementation
    ${QRCODE_SRC_DIR}/qr_encode.c             # QR Code generator
    ${SSS_REF_DIR}/hazmat.c                      # sss_ref low-level SSS
    ${SSS_RANDOMBYTES_DIR}/randombytes.c         # dsprenkels/randombytes
)

target_include_directories(sss_test PRIVATE
    ${SSS_SRC_DIR}                               # for shamir.h
    ${QRCODE_SRC_DIR}                            # for qr_encode.h
    ${SSS_REF_DIR}                               # for hazmat.h
    ${SSS_RANDOMBYTES_DIR}                       # for randombytes.h
    ${CMAKE_CURRENT_SOURCE_DIR}/stubs            # for <zephyr/random/random.h>
)

target_link_libraries(sss_test PRIVATE
    GTest::GTest
    GTest::Main
)

# ---------------------------------------------------------------------------
# base32_test — Base32 codec tests only (standalone executable)
# Build with: cmake --build tests/build-native --target base32_test
# ---------------------------------------------------------------------------
add_executable(base32_test
    main.cpp
    test_base32.cpp
    ${COMPRESSION_SRC_DIR}/encoding/base32.c           # Base32 codec
)

target_include_directories(base32_test PRIVATE
    ${COMPRESSION_SRC_DIR}/encoding               # for base32.h
)

target_link_libraries(base32_test PRIVATE
    GTest::GTest
    GTest::Main
)

# ---------------------------------------------------------------------------
# wl_codec_test — generic word-list codec tests (BIP-39 + SLIP-39, standalone)
# Build with: cmake --build tests/build-native --target wl_codec_test
# ---------------------------------------------------------------------------
add_executable(wl_codec_test
    main.cpp
    test_wl_codec.cpp
    ${COMPRESSION_SRC_DIR}/word_list/wl_codec.c           # generic word-list codec
    ${COMPRESSION_SRC_DIR}/word_list/bip39_words.c        # BIP-39 English wordlist
    ${COMPRESSION_SRC_DIR}/word_list/slip39_words.c       # SLIP-39 English wordlist
)

target_include_directories(wl_codec_test PRIVATE
    ${COMPRESSION_SRC_DIR}/word_list                  # for wl_codec.h / *_words.h
)

target_link_libraries(wl_codec_test PRIVATE
    GTest::GTest
    GTest::Main
)

# ---------------------------------------------------------------------------
# share_base32_test — Share "x:hex <-> x:base32" codec tests (standalone)
# Build with: cmake --build tests/build-native --target share_base32_test
# ---------------------------------------------------------------------------
add_executable(share_base32_test
    main.cpp
    test_share_base32.cpp
    ${COMPRESSION_SRC_DIR}/encoding/share_base32.c           # Share text codec
    ${COMPRESSION_SRC_DIR}/encoding/base32.c                 # Base32 codec
)

target_include_directories(share_base32_test PRIVATE
    ${COMPRESSION_SRC_DIR}/encoding               # for share_base32.h
    ${SSS_SRC_DIR}                               # for sss.h (SSS_MAX_SECRET_LEN)
)

target_link_libraries(share_base32_test PRIVATE
    GTest::GTest
    GTest::Main
)

# ---------------------------------------------------------------------------
# qrcode_test — QR Code tests only (standalone executable)
# Build with: cmake --build tests/build-native --target qrcode_test
# ---------------------------------------------------------------------------
add_executable(qrcode_test
    main.cpp
    test_qrcode.cpp
    ${QRCODE_SRC_DIR}/qr_encode.c             # QR Code generator
)

target_include_directories(qrcode_test PRIVATE
    ${QRCODE_SRC_DIR}                            # for qr_encode.h
)

target_link_libraries(qrcode_test PRIVATE
    GTest::GTest
    GTest::Main
)

# ---------------------------------------------------------------------------
# svg_test — QR Code → SVG conversion tests only (standalone executable)
# Build with: cmake --build tests/build-native --target svg_test
# ---------------------------------------------------------------------------
add_executable(svg_test
    main.cpp
    test_svg.cpp
    ${QRCODE_SRC_DIR}/qr_encode.c             # QR Code generator
    ${SVG_SRC_DIR}/qrcode_to_svg.c            # QR Code → SVG converter
)

target_include_directories(svg_test PRIVATE
    ${QRCODE_SRC_DIR}                            # for qr_encode.h
    ${SVG_SRC_DIR}                               # for qrcode_to_svg.h
)

# Absolute path to the golden reference SVG directory so the tests can locate
# the seed-phrase share reference files regardless of the working directory.
target_compile_definitions(svg_test PRIVATE
    REFERENCE_SVG_DIR="${CMAKE_CURRENT_SOURCE_DIR}/reference/svg"
)

target_link_libraries(svg_test PRIVATE
    GTest::GTest
    GTest::Main
)

# ---------------------------------------------------------------------------
# qr_decode_test — QR Code decoder (quirc/qr_decode_quirc.c + quirc) tests
# Build with: cmake --build tests/build-native --target qr_decode_test
# ---------------------------------------------------------------------------
add_executable(qr_decode_test
    main.cpp
    test_qr_decode_quirc.cpp
    ${QRCODE_SRC_DIR}/quirc/qr_decode_quirc.c   # Decoder wrapper (our code)
    ${QUIRC_DIR}/quirc.c                      # quirc core
    ${QUIRC_DIR}/decode.c
    ${QUIRC_DIR}/identify.c
    ${QUIRC_DIR}/version_db.c
)

target_include_directories(qr_decode_test PRIVATE
    ${QRCODE_SRC_DIR}                            # for qr_decode.h
    ${QUIRC_DIR}                                 # for quirc.h
)

target_link_libraries(qr_decode_test PRIVATE
    GTest::GTest
    GTest::Main
    m                                            # quirc's identify.c uses sqrt()
)

# ---------------------------------------------------------------------------
# qr_decode_zxing_test — QR Code decoder (zxing/qr_decode_zxing.cpp + ZXing-cpp)
# tests. Mirrors the quirc qr_decode_test target but links the ZXing-cpp QR-only
# reader subset (same source list as the firmware build in CMakeLists.txt).
# ---------------------------------------------------------------------------
add_executable(qr_decode_zxing_test
    main.cpp
    test_qr_decode_zxing.cpp
    ${QRCODE_SRC_DIR}/zxing/qr_decode_zxing.cpp  # Decoder wrapper (our code)
    ${ZXING_DIR}/Barcode.cpp
    ${ZXING_DIR}/BarcodeFormat.cpp
    ${ZXING_DIR}/BitMatrix.cpp
    ${ZXING_DIR}/CharacterSet.cpp
    ${ZXING_DIR}/CreateBarcode.cpp
    ${ZXING_DIR}/Content.cpp
    ${ZXING_DIR}/ECI.cpp
    ${ZXING_DIR}/Error.cpp
    ${ZXING_DIR}/GTIN.cpp
    ${ZXING_DIR}/JSON.cpp
    ${ZXING_DIR}/ReadBarcode.cpp
    ${ZXING_DIR}/ReedSolomon.cpp
    ${ZXING_DIR}/Utf.cpp
    # WriteBarcode.cpp is writer-only (unused by the QR reader). Since v3.2.0
    # it calls ZXing::ToSVG() from BitMatrixIO.cpp, which we do not compile.
    ${ZXING_DIR}/ZXingCpp.cpp
    ${ZXING_DIR}/BitArray.cpp
    ${ZXING_DIR}/HRI.cpp
    ${ZXING_DIR}/BinaryBitmap.cpp
    ${ZXING_DIR}/BitSource.cpp
    ${ZXING_DIR}/ConcentricFinder.cpp
    ${ZXING_DIR}/GlobalHistogramBinarizer.cpp
    ${ZXING_DIR}/GridSampler.cpp
    ${ZXING_DIR}/HybridBinarizer.cpp
    ${ZXING_DIR}/LocalGrid.cpp
    ${ZXING_DIR}/MultiFormatReader.cpp
    ${ZXING_DIR}/PerspectiveTransform.cpp
    ${ZXING_DIR}/ResultPoint.cpp
    ${ZXING_DIR}/TextDecoder.cpp
    ${ZXING_DIR}/WhiteRectDetector.cpp
    ${ZXING_DIR}/qrcode/QRCodecMode.cpp
    ${ZXING_DIR}/qrcode/QRErrorCorrectionLevel.cpp
    ${ZXING_DIR}/qrcode/QRVersion.cpp
    ${ZXING_DIR}/qrcode/QRBitMatrixParser.cpp
    ${ZXING_DIR}/qrcode/QRDataBlock.cpp
    ${ZXING_DIR}/qrcode/QRDecoder.cpp
    ${ZXING_DIR}/qrcode/QRDetector.cpp
    ${ZXING_DIR}/qrcode/QRFormatInformation.cpp
    ${ZXING_DIR}/qrcode/QRReader.cpp
    ${ZXING_DIR}/libzueci/zueci.c
)

target_include_directories(qr_decode_zxing_test PRIVATE
    ${QRCODE_SRC_DIR}                            # for qr_decode.h
    ${QRCODE_SRC_DIR}/zxing                      # for the static Version.h
    ${ZXING_DIR}                                 # for ReadBarcode.h etc.
)

target_compile_definitions(qr_decode_zxing_test PRIVATE
    ZXING_INTERNAL
)

set_target_properties(qr_decode_zxing_test PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
)

target_link_libraries(qr_decode_zxing_test PRIVATE
    GTest::GTest
    GTest::Main
)

# ---------------------------------------------------------------------------
# Register tests with ctest
# ---------------------------------------------------------------------------
add_test(NAME sss_test COMMAND sss_test)

# Launch the Base32 codec unit tests (Base32Test suite) via the dedicated binary.
add_test(NAME base32_test COMMAND base32_test)

# Launch the share base32 codec unit tests (ShareBase32Test suite).
add_test(NAME share_base32_test COMMAND share_base32_test)

# Launch the word-list codec unit tests (WlCodecTest suite).
add_test(NAME wl_codec_test COMMAND wl_codec_test)

# Launch the QR code unit tests (QRCodeTest suite) via the dedicated binary.
add_test(NAME qrcode_test COMMAND qrcode_test)

# Launch the SVG unit tests (SVGTest suite) via the dedicated binary.
add_test(NAME svg_test COMMAND svg_test)

# Launch the QR code decoder unit tests (QRDecodeTest suite).
add_test(NAME qr_decode_test COMMAND qr_decode_test)

# Launch the ZXing-cpp QR code decoder unit tests (QRDecodeZxingTest suite).
add_test(NAME qr_decode_zxing_test COMMAND qr_decode_zxing_test)

set(HTTP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../src/access-point/http)
add_executable(http_test
    test_http.cpp mockup/sys_rand_stub.c
    ${HTTP_DIR}/src/http_handlers.c ${HTTP_DIR}/src/http_router.c ${HTTP_DIR}/src/http_types.c
    ${SSS_SRC_DIR}/sss.c ${QRCODE_SRC_DIR}/qr_encode.c ${SVG_SRC_DIR}/qrcode_to_svg.c
    ${COMPRESSION_SRC_DIR}/encoding/base32.c ${COMPRESSION_SRC_DIR}/encoding/share_base32.c
    ${COMPRESSION_SRC_DIR}/word_list/wl_codec.c
    ${COMPRESSION_SRC_DIR}/word_list/bip39_words.c ${COMPRESSION_SRC_DIR}/word_list/slip39_words.c
)
target_include_directories(http_test PRIVATE
    stubs ${HTTP_DIR}/inc ${SSS_SRC_DIR} ${QRCODE_SRC_DIR} ${SVG_SRC_DIR}
    ${COMPRESSION_SRC_DIR}/encoding ${COMPRESSION_SRC_DIR}/word_list
)
target_compile_definitions(http_test PRIVATE CONFIG_RELIC_QR_DECODE_SERVER=1 QR_DECODE_MAX_DIM=640)
target_link_libraries(http_test PRIVATE GTest::GTest GTest::Main)
add_test(NAME http_test COMMAND http_test)

# ---------------------------------------------------------------------------
# Coverage report — run the tests then generate a gcovr HTML/XML report.
#   cmake --build <build-dir> --target coverage
# Only the sources under src/ are reported (external/sss, stubs and test
# files are filtered out). bip39_words.c is a generated word-list table and
# is excluded from the metrics.
# ---------------------------------------------------------------------------
if(ENABLE_COVERAGE)
    find_program(GCOVR_EXECUTABLE gcovr REQUIRED)

    # Absolute, normalized path to the repository root (resolves the "..").
    get_filename_component(COVERAGE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

    add_custom_target(coverage
        DEPENDS sss_test base32_test wl_codec_test share_base32_test qrcode_test svg_test qr_decode_test qr_decode_zxing_test http_test
        COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} --output-on-failure --verbose
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/coverage
        COMMAND ${GCOVR_EXECUTABLE} -r ${COVERAGE_ROOT}
            --object-directory ${CMAKE_BINARY_DIR}
            --filter src/.*
            --exclude .*bip39_words.*
            --exclude .*slip39_words.*
            --exclude .*cpp_psram_operators.*
            --html-details ${CMAKE_BINARY_DIR}/coverage/index.html
            --xml ${CMAKE_BINARY_DIR}/coverage/coverage.xml
            --print-summary
        WORKING_DIRECTORY ${COVERAGE_ROOT}
        COMMENT "Generating gcovr coverage report"
        VERBATIM)
endif()
