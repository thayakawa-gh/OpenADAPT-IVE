cmake_minimum_required(VERSION 3.28)

set(PACKAGE_NAME OpenADAPT-IVE)
# 配布名と画面表示を揃える。設定ファイルやプロセス間通信の識別子は既存環境との互換性を保つ。
set(IVE_APP_NAME "ADAPT-IVE")
set(IVE_APP_TITLE "unAdaptable Data Analysis and Processing Toolkit - Interactive Visualization / Integrated Analysis Environment")
set(IVE_APP_VERSION "2.0.0-alpha0")
set(IVE_APP_COPYRIGHT "Copyright © 2017–2026 T.Hayakawa")

# 公開先が決まった項目だけHelpに表示する。利用者が指定したURLは引き続き優先する。
set(IVE_WIKI_URL "" CACHE STRING "Documentation URL for the Help menu")
set(IVE_ISSUES_URL "https://github.com/thayakawa-gh/OpenADAPT-IVE/issues" CACHE STRING "Issue tracker URL for the Help menu")

project(${PACKAGE_NAME}Package)

include(CTest)

add_subdirectory(Renderer)
add_subdirectory(PluginSDK)
add_subdirectory(IVE)
