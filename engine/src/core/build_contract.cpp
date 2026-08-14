#if defined(_CPPRTTI) || defined(__GXX_RTTI) || defined(__cpp_rtti)
#error "leisure_engine must be compiled without C++ RTTI"
#endif

#if defined(_CPPUNWIND) || defined(__EXCEPTIONS) || defined(__cpp_exceptions)
#error "leisure_engine must be compiled without C++ exception handling"
#endif

namespace leisure::detail {

// This translation unit intentionally has no runtime behavior. Its
// preprocessor checks make the engine target's no-RTTI/no-exceptions contract
// fail at compile time on every supported compiler family.
void EnforceEngineBuildContract() {}

} // namespace leisure::detail
