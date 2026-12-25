# The compiler cache lives only on the hosted runners.
AGREE_COMPILER_CACHE = $$(AGREE_COMPILER_CACHE)
!win32:!isEmpty(AGREE_COMPILER_CACHE) {
    QMAKE_CXX = ccache $$QMAKE_CXX
    QMAKE_CC = ccache $$QMAKE_CC
}
# Apple Clang 17 requires an explicit declaration of __yield used by Qt 6.10.
macx:contains(QMAKE_APPLE_DEVICE_ARCHS, arm64): QMAKE_CXXFLAGS += -include arm_acle.h
