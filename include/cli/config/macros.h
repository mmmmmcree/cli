#pragma once

// The module interface overrides this locally after loading standard headers.
#ifndef LCF_CLI_EXPORT
#define LCF_CLI_EXPORT
#endif

#ifndef LCF_CLI_NO_UNIQUE_ADDRESS
#if defined(_MSC_VER)
#define LCF_CLI_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define LCF_CLI_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif
#endif
