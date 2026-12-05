#pragma once
#include <string>
namespace mwmp
{
    // Diagnostic entry point shared by the test executable and the OpenMW client.
    // No character or world state is applied at this stage.
    int runClientConnectionCheck(int argc, char** argv);
}
