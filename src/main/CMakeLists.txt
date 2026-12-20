idf_component_register(SRCS "main.c"
                    INCLUDE_DIRS "."
                    EMBED_TXTFILES "${CMAKE_CURRENT_SOURCE_DIR}/index.html"
                                   "${CMAKE_CURRENT_SOURCE_DIR}/style.css"
                                   "${CMAKE_CURRENT_SOURCE_DIR}/app.js")
