#pragma once
#include "ai/AiTypes.h"

// Rujukan ke file (dan baris first–last; 0 = seluruh file) dengan penulisan yang dipahami CLI-nya, sehingga CLI
// membaca sendiri isinya. Path yang berada di dalam `workDir` ditulis relatif.
wxString AgentReference(AiProvider p, const wxString& path, const wxString& workDir, int first, int last);
