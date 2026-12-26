cmake_minimum_required(VERSION 3.20)
project(IVEDemos LANGUAGES CXX)

# 各デモを単独でビルドしたときの配置は維持し、一括配布ではReaderのターゲットだけを再利用する。
# 本体のインストール先とは分け、ユーザー用ディレクトリにそのまま展開できる構成にする。
add_custom_target(IVEDemos ALL)
function(add_demo directory reader)
    add_subdirectory("${directory}" EXCLUDE_FROM_ALL)
    add_dependencies(IVEDemos ${reader})
    install(TARGETS ${reader}
            RUNTIME DESTINATION plugins/readers
            LIBRARY DESTINATION plugins/readers)

    # OS固有のファイル名に置換する前のWorkflowを使い、入力データをその隣に置く。
    foreach(file IN LISTS ARGN)
        install(FILES "${directory}/${file}" DESTINATION workflows)
    endforeach()
endfunction()

add_demo(japan-earthquakes JapanEarthquakes Japan.yaml Japan.tsv JapanCoastline.tsv)
add_demo(germany-flights GermanyFlights Germany.yaml Germany.tsv)
add_demo(cms-four-leptons CMSFourLeptons CMS.yaml CMS.tsv)
install(FILES cms-four-leptons/calculations/CMSPair.yaml DESTINATION calculations)

# 各データの出典・利用条件はTSVの冒頭に残し、Readerの許諾文と区別する。
install(FILES ../LICENSE DESTINATION . RENAME ReaderLicense.txt)
