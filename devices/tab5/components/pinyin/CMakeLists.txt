# Google's pinyin engine, from Android's PinyinIME (https://android.googlesource.com/platform/packages/inputmethods/PinyinIME
# at 49aebad1c1cfbbcaa9288ffed5161e79e57c3679, Apache 2.0: google/NOTICE), its source as it is but for a few fixes, marked
# "Changed for XiaomanHID"; pinyin.cpp is ours around it.
# Its dictionary, google/dict_pinyin.dat, goes on the card (tools/remote/xh.py fonts)
file(GLOB GOOGLE_SRC "google/share/*.cpp")
idf_component_register(SRCS pinyin.cpp ${GOOGLE_SRC} INCLUDE_DIRS include PRIV_INCLUDE_DIRS google/include shim PRIV_REQUIRES pthread)
set_source_files_properties(${GOOGLE_SRC} PROPERTIES COMPILE_OPTIONS "-w")
