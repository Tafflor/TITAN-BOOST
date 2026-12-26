find_package(Qt6 REQUIRED COMPONENTS Test Network)
# Getrennte Programme, damit ctest sie parallel ausfuehren kann.
foreach(name logic backup cleaner storage update system gaming fps benchmark)
  add_executable(test_${name} test_${name}.cpp)
  target_link_libraries(test_${name} PRIVATE titan_core Qt6::Test d3d11)
  add_test(NAME ${name} COMMAND test_${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 90 ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endforeach()
# Leistungsmessungen brauchen den Rechner fuer sich.
# Beide nutzen dieselbe ETW-Sitzung.
set_tests_properties(gaming fps PROPERTIES RESOURCE_LOCK etw)
set_tests_properties(benchmark PROPERTIES RUN_SERIAL TRUE)
# Rendert alle Seiten mit echten Daten in PNG-Dateien.
add_executable(ui_snapshot ui_snapshot.cpp)
target_link_libraries(ui_snapshot PRIVATE titan_ui)
target_link_libraries(test_storage PRIVATE titan_ui)
target_link_libraries(test_update PRIVATE Qt6::Network)
