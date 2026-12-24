#include "rose/eval/nnue/embedded.hpp"

namespace rose::eval::nnue {

#ifdef ROSE_NETWORK_FILE
  alignas(EmbeddedNetwork) const char g_embedded_network_raw[] = {
#embed ROSE_NETWORK_FILE
  };
#else
  alignas(EmbeddedNetwork) const char g_embedded_network_raw[0] = {};
#endif

}  // namespace rose::eval::nnue
