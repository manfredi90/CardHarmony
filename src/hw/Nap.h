// Light sleep: everything stops where it is, and a key press starts it again.
#pragma once

namespace ch {

// Sleeps until the keyboard has something to tell: any key going down or up. Memory, screen
// contents and remote state stay as they are. Returns false, at once, when it could not sleep.
bool napUntilKey();

}  // namespace ch
