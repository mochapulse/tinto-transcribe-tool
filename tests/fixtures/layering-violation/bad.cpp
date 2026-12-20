// Deliberate violation used only by the layering-mutation test: an entrypoint file that
// includes a core header. It is never compiled.
#include "tinto/app/app.hpp"
#include "tinto/job_store.hpp"
