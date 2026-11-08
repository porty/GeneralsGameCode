// Reference build only (not part of the tree): symbols the Zero Hour MinGW
// device library leaves out; a headless replay never calls them.
class GameWindow;
enum WindowMsgHandledType { MSG_IGNORED_STUB = 0 };
void ReloadAllTextures() {}
void OSDisplaySetBusyState(bool, bool) {}
WindowMsgHandledType MOTDSystem(GameWindow *, unsigned int, unsigned int, unsigned int) { return MSG_IGNORED_STUB; }
