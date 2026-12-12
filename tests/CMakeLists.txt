find_package(Qt6 REQUIRED COMPONENTS Test Sql Network)

add_executable(test_librarydatabase test_librarydatabase.cpp)
target_link_libraries(test_librarydatabase PRIVATE Qt6::Test Qt6::Sql QuesterLibrary)
target_include_directories(test_librarydatabase PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_librarydatabase COMMAND test_librarydatabase)

add_executable(test_jellyfinclient test_jellyfinclient.cpp)
target_link_libraries(test_jellyfinclient PRIVATE Qt6::Test Qt6::Network Qt6::Sql QuesterLibrary)
target_include_directories(test_jellyfinclient PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_jellyfinclient COMMAND test_jellyfinclient)

add_executable(test_queuemanager test_queuemanager.cpp)
target_link_libraries(test_queuemanager
    PRIVATE Qt6::Test Qt6::Network Qt6::Sql Qt6::Multimedia QuesterPlayer QuesterLibrary)
target_include_directories(test_queuemanager PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_queuemanager COMMAND test_queuemanager)

# The models are compiled into the quester executable, not a library — the
# test target compiles their sources directly.
add_executable(test_models test_models.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/models/qtrackmodel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/models/qalbummodel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/models/qartistmodel.cpp)
target_link_libraries(test_models PRIVATE Qt6::Test Qt6::Sql QuesterLibrary)
target_include_directories(test_models
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src ${CMAKE_CURRENT_SOURCE_DIR}/../src/library)
add_test(NAME test_models COMMAND test_models)

# Material You palette math is pure C++/QtGui — testable on desktop.
add_executable(test_materialpalette test_materialpalette.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/theming/materialpalette.cpp)
target_link_libraries(test_materialpalette PRIVATE Qt6::Test Qt6::Gui)
target_include_directories(test_materialpalette PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_materialpalette COMMAND test_materialpalette)

# Android Visualizer FFT decode / bar mapping — pure C++, testable on desktop.
add_executable(test_visualizerfft test_visualizerfft.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../src/audiovisualizer_fft.cpp)
target_link_libraries(test_visualizerfft PRIVATE Qt6::Test)
target_include_directories(test_visualizerfft PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_visualizerfft COMMAND test_visualizerfft)
