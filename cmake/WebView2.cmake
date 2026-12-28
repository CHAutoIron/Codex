# An administrator can use an offline copy of the extracted Microsoft.Web.WebView2 NuGet package.
set(AIOA_WEBVIEW2_SDK "" CACHE PATH "Extracted Microsoft.Web.WebView2 1.0.1901.177")
if(NOT AIOA_WEBVIEW2_SDK)
    include(FetchContent)
    FetchContent_Declare(webview2
        URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.1901.177/microsoft.web.webview2.1.0.1901.177.nupkg
        DOWNLOAD_NAME webview2.zip
        URL_HASH SHA256=464360d5eedcae0e95b0a3fe13c74b496bc9b542980ff8ecebd9ff7ea37ca39e
        TLS_VERIFY ON)
    FetchContent_MakeAvailable(webview2)
    set(AIOA_WEBVIEW2_SDK "${webview2_SOURCE_DIR}")
endif()
set(loader "${AIOA_WEBVIEW2_SDK}/runtimes/win-x64/native/WebView2Loader.dll")
target_include_directories(review_ui PRIVATE "${AIOA_WEBVIEW2_SDK}/build/native/include")
target_link_libraries(review_ui PRIVATE ole32 uuid)
if(MINGW AND CMAKE_CROSSCOMPILING)
    # The SDK uses Windows case conventions for this system header.
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/webview-compat/EventToken.h" "#include <eventtoken.h>\n")
    target_include_directories(review_ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/webview-compat")
endif()
add_custom_command(TARGET AIOA POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${loader}" "$<TARGET_FILE_DIR:AIOA>/WebView2Loader.dll" VERBATIM)
install(FILES "${loader}" DESTINATION .)
