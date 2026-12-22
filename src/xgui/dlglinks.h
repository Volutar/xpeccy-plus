#pragma once

// Windows: the lists of Qt's own file dialogs leave out the shortcuts that lead to a computer
// the user does not go to (szx_net_shares: read at each call, for the listings after it).
// Called on the window's thread, before each show of a dialog.
void dialog_filter_shortcuts();
