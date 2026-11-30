# CMake generated Testfile for 
# Source directory: /home/xande/projects/FinalProject/Final_starter
# Build directory: /home/xande/projects/FinalProject/Final_starter/build-timing
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(p2_regression "/home/xande/projects/FinalProject/Final_starter/build-timing/test_p2")
set_tests_properties(p2_regression PROPERTIES  WORKING_DIRECTORY "/home/xande/projects/FinalProject/Final_starter/build-timing" _BACKTRACE_TRIPLES "/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;117;add_test;/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;0;")
add_test(p3_tool_loop "/home/xande/projects/FinalProject/Final_starter/build-timing/test_loop")
set_tests_properties(p3_tool_loop PROPERTIES  WORKING_DIRECTORY "/home/xande/projects/FinalProject/Final_starter/build-timing" _BACKTRACE_TRIPLES "/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;121;add_test;/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;0;")
add_test(final "/home/xande/projects/FinalProject/Final_starter/build-timing/test_final")
set_tests_properties(final PROPERTIES  WORKING_DIRECTORY "/home/xande/projects/FinalProject/Final_starter/build-timing" _BACKTRACE_TRIPLES "/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;125;add_test;/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;0;")
add_test(e2e "bash" "/home/xande/projects/FinalProject/Final_starter/tests/e2e/run_e2e.sh" "/home/xande/projects/FinalProject/Final_starter/build-timing/miniharness")
set_tests_properties(e2e PROPERTIES  WORKING_DIRECTORY "/home/xande/projects/FinalProject/Final_starter" _BACKTRACE_TRIPLES "/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;144;add_test;/home/xande/projects/FinalProject/Final_starter/CMakeLists.txt;0;")
