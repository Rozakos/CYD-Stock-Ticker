#pragma once

// A yes-or-no question on top of the current screen.
namespace confirm {

// `action` names the button that calls `yes`; the other one says "Cancel". The
// texts must stay valid while the question is up.
void ask(const char* title, const char* question, const char* action, void (*yes)());

}  // namespace confirm
