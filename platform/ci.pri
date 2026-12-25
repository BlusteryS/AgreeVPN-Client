# The compiler cache lives only on the hosted runners.
AGREE_COMPILER_CACHE = $$(AGREE_COMPILER_CACHE)
!win32:!isEmpty(AGREE_COMPILER_CACHE) {
    QMAKE_CXX = ccache $$QMAKE_CXX
    QMAKE_CC = ccache $$QMAKE_CC
}
