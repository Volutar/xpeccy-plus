#pragma once

// Windows: the lists of Qt's own file dialogs leave out what leads to a computer the user does
// not go to (szx_net_shares: read at each call, for the listings after it): shortcuts, links to
// files, and links to folders if they are named *.lnk. Also the shortcuts that cannot be read or
// do not say where they lead.
// Called on the window's thread, before each show of a dialog.
void dialog_filter_shortcuts();
