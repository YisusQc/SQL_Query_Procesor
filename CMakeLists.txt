cmake_minimum_required(VERSION 3.16)

project(AnalizadorLexicoSQL VERSION 3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# El catalogo se carga desde JSON usando nlohmann/json.
find_package(nlohmann_json CONFIG REQUIRED)

# Biblioteca compartida: Lexer + Parser LL(1) + Catalogo + AST

add_library(sql_core
  src/lexer/Lexer.cpp
  src/parser/Grammar.cpp
  src/parser/FirstFollow.cpp
  src/parser/ParsingTable.cpp
  src/parser/Parser.cpp
  src/catalog/CatalogManager.cpp
  src/ast/ASTBuilder.cpp
  src/ast/ASTTranslator.cpp
  src/ast/ASTPrinter.cpp
  src/semantic/SemanticAnalyzer.cpp
)

target_include_directories(sql_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src/common
  ${CMAKE_CURRENT_SOURCE_DIR}/src/lexer
  ${CMAKE_CURRENT_SOURCE_DIR}/src/parser
  ${CMAKE_CURRENT_SOURCE_DIR}/src/catalog
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ast
  ${CMAKE_CURRENT_SOURCE_DIR}/src/semantic
)

target_link_libraries(sql_core PRIVATE nlohmann_json::nlohmann_json)

# Aplicacion de consola

add_executable(sql_processor src/app/main.cpp)

target_link_libraries(sql_processor PRIVATE sql_core)

# Pruebas automatizadas

include(CTest)

if(BUILD_TESTING)
  function(add_sql_test target test_name)
    set(test_source "${CMAKE_CURRENT_SOURCE_DIR}/tests/${target}.cpp")
    if(EXISTS "${test_source}")
      add_executable(${target} "${test_source}")
      target_link_libraries(${target} PRIVATE sql_core)
      target_include_directories(${target} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
      )
      add_test(NAME ${test_name} COMMAND ${target})

      # Permite que catalog_tests abra catalog/schema.json
      # usando una ruta relativa a la raiz del proyecto.
      set_tests_properties(${test_name} PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
      )
    else()
        message(STATUS "Prueba omitida (${test_name}): no existe ${test_source}")
    endif()
  endfunction()

  add_sql_test(lexer_tests      LexerTests)
  add_sql_test(grammar_tests    GrammarTests)
  add_sql_test(parser_tests     ParserTests)
  add_sql_test(catalog_tests    CatalogTests)
  add_sql_test(ast_tests        ASTTests)
  add_sql_test(parser_ast_tests ParserASTTests)
  add_sql_test(semantic_tests   SemanticTests)
endif()

