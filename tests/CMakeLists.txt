find_package(Qt6 REQUIRED COMPONENTS Test Sql)

add_executable(test_librarydatabase test_librarydatabase.cpp)
target_link_libraries(test_librarydatabase PRIVATE Qt6::Test Qt6::Sql QuesterLibrary)
target_include_directories(test_librarydatabase PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
add_test(NAME test_librarydatabase COMMAND test_librarydatabase)
