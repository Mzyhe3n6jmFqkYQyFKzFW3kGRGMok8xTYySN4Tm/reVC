#include "common.h"

#include <deque>
#include <string>

#include "luaconsole.h"
#include "LuaVM.h"

#include "imgui.h"

#ifdef _WIN32
#include <windows.h>
#endif

extern void StoreIni(const char *section, const char *key, int32 value);
extern void StoreIni(const char *section, const char *key, bool value);
extern bool ReadIniIfExists(const char *section, const char *key, int32 *value);
extern bool ReadIniIfExists(const char *section, const char *key, bool *value);

// Enough to scroll back through a bad script without holding the whole log.
#define CONSOLE_MAX_LINES	2000

namespace {

struct Line
{
	std::string text;
	bool error;
};

std::deque<Line> s_lines;
bool s_open;
bool s_scrollToBottom;
bool s_focusInput;

char s_input[512];
// A change handed to the active field, applied by its callback on the next
// frame (see SetInput).
char s_pendingInput[512];
bool s_applyPending;
std::deque<std::string> s_history;
int32 s_historyAt = -1;

int32 s_x = 420, s_y = 130;
int32 s_width = 760, s_height = 460;

void
Push(const char *text, bool error)
{
	Line line;
	line.text = text ? text : "";
	line.error = error;
	s_lines.push_back(line);
	while((int32)s_lines.size() > CONSOLE_MAX_LINES)
		s_lines.pop_front();
	s_scrollToBottom = true;
}

}	// namespace

void
CLuaConsole::AddLine(const char *line)
{
	Push(line, false);
}

void
CLuaConsole::Clear(void)
{
	s_lines.clear();
	s_scrollToBottom = true;
}

void
CLuaConsole::AddError(const char *where, const char *message)
{
	char text[600];
	snprintf(text, sizeof(text), "%s%s%s", where ? where : "",
	         where && where[0] ? ": " : "", message ? message : "");
	Push(text, true);
}

bool
CLuaConsole::IsOpen(void)
{
	return s_open;
}

void
CLuaConsole::SetOpen(bool open)
{
	s_open = open;
	if(open){
		s_scrollToBottom = true;
		// the line is what the console is for, so it takes the keyboard at once
		s_focusInput = true;
	}
}

void
CLuaConsole::Toggle(void)
{
	SetOpen(!s_open);
}

void
CLuaConsole::LoadSettings(void)
{
	ReadIniIfExists("Debug", "LuaConsole", &s_open);
	ReadIniIfExists("Debug", "LuaX", &s_x);
	ReadIniIfExists("Debug", "LuaY", &s_y);
	ReadIniIfExists("Debug", "LuaWidth", &s_width);
	ReadIniIfExists("Debug", "LuaHeight", &s_height);
}

void
CLuaConsole::SaveSettings(void)
{
	int32 open = s_open;
	StoreIni("Debug", "LuaConsole", open);
	StoreIni("Debug", "LuaX", s_x);
	StoreIni("Debug", "LuaY", s_y);
	StoreIni("Debug", "LuaWidth", s_width);
	StoreIni("Debug", "LuaHeight", s_height);
}

static void
RunInput(void)
{
	char code[512];
	snprintf(code, sizeof(code), "%s", s_input);
	// the line is done: a completion still pending must not land in the next one
	s_input[0] = '\0';
	s_applyPending = false;

	char text[700];
	snprintf(text, sizeof(text), "> %s", code);
	CLuaConsole::AddLine(text);

	if(s_history.empty() || s_history.back() != code)
		s_history.push_back(code);
	if(s_history.size() > 100)
		s_history.pop_front();
	s_historyAt = -1;

	// only commands: a line of Lua is `lua <code>`
	char result[1024];
	int32 handled = CLuaVM::RunCommand(code, result, sizeof(result));
	if(handled < 0)
		CLuaConsole::AddError("console", result);
	else if(handled == 0)
		CLuaConsole::AddError("console", "unknown command, try `help`");

	// running a line takes the focus away; the next one starts at once instead
	// of needing a click first
	s_focusInput = true;
}

// While the field is active ImGui keeps its own copy of the text, so a change
// made from here is handed to it through this callback. Writing into s_input
// alone would only be read again once the field loses focus - which is why the
// history and the completion looked like they did nothing.
static void
SetInput(const char *text)
{
	snprintf(s_pendingInput, sizeof(s_pendingInput), "%s", text);
	s_applyPending = true;
}

static int
InputCallback(ImGuiInputTextCallbackData *data)
{
	if(!s_applyPending)
		return 0;
	s_applyPending = false;

	data->DeleteChars(0, data->BufTextLen);
	data->InsertChars(0, s_pendingInput);
	data->CursorPos = data->BufTextLen;
	data->SelectionStart = data->SelectionEnd = data->CursorPos;
	return 0;
}

// Tab completes the word at the end of the line. The console command table in
// Lua decides what the candidates are (the command itself, or a story name
// after `story `), so a command registered by a script completes at once.
static void
CompleteInput(void)
{
	char next[512];
	char matched[512];
	if(!CLuaVM::Complete(s_input, next, sizeof(next), matched, sizeof(matched))){
		debug("console: completion of '%s' failed\n", s_input);
		return;
	}
	debug("console: completion '%s' -> '%s' [%s]\n", s_input, next, matched);

	if(strcmp(next, s_input) != 0){
		// the word grew: one candidate, or the prefix they share
		SetInput(next);
		return;
	}

	// nothing to add, so say what the prefix can be
	if(matched[0] != '\0')
		CLuaConsole::AddLine(matched);
}

bool
CLuaConsole::HandleInput(unsigned int message, unsigned long long wParam)
{
	if(!s_open)
		return false;
#ifdef _WIN32
	ImGuiIO &io = ImGui::GetIO();

	if(message == WM_CHAR){
		// the toggle key would otherwise type itself into the line
		if(GetAsyncKeyState(VK_OEM_3) & 0x8000)
			return true;
		// control characters are not text: the keys below carry those
		unsigned int c = (unsigned int)wParam;
		if(c >= 32 && c != 127)
			io.AddInputCharacter(c);
		return true;
	}

	if(message == WM_KEYDOWN || message == WM_KEYUP){
		bool down = message == WM_KEYDOWN;

		if(wParam == VK_SHIFT)
			io.AddKeyEvent(ImGuiMod_Shift, down);
		else if(wParam == VK_CONTROL)
			io.AddKeyEvent(ImGuiMod_Ctrl, down);
		else if(wParam == VK_MENU)
			io.AddKeyEvent(ImGuiMod_Alt, down);

		ImGuiKey key = ImGuiKey_None;
		switch(wParam){
		case VK_BACK:	key = ImGuiKey_Backspace; break;
		case VK_TAB:	key = ImGuiKey_Tab; break;
		case VK_RETURN:	key = ImGuiKey_Enter; break;
		case VK_ESCAPE:	key = ImGuiKey_Escape; break;
		case VK_DELETE:	key = ImGuiKey_Delete; break;
		case VK_HOME:	key = ImGuiKey_Home; break;
		case VK_END:	key = ImGuiKey_End; break;
		case VK_LEFT:	key = ImGuiKey_LeftArrow; break;
		case VK_RIGHT:	key = ImGuiKey_RightArrow; break;
		case VK_UP:	key = ImGuiKey_UpArrow; break;
		case VK_DOWN:	key = ImGuiKey_DownArrow; break;
		case VK_PRIOR:	key = ImGuiKey_PageUp; break;
		case VK_NEXT:	key = ImGuiKey_PageDown; break;
		default: break;
		}
		if(key != ImGuiKey_None)
			io.AddKeyEvent(key, down);

		// the console owns the keyboard while it is open, or typing would also
		// press game buttons
		return true;
	}
	return false;
#else
	(void)message;
	(void)wParam;
	return false;
#endif
}

void
CLuaConsole::Process(void)
{
#ifdef _WIN32
	// ~ is not one of the keys the pad maps, so ask Windows directly
	static bool wasDown;
	bool down = (GetAsyncKeyState(VK_OEM_3) & 0x8000) != 0;
	if(down && !wasDown)
		Toggle();
	wasDown = down;
#endif
}

void
CLuaConsole::Render(void)
{
	if(!s_open)
		return;

	ImGui::SetNextWindowPos(ImVec2((float)s_x, (float)s_y), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2((float)s_width, (float)s_height), ImGuiCond_FirstUseEver);
	// the debug window often sits under it, so no text may show through
	ImGui::SetNextWindowBgAlpha(1.0f);

	bool open = true;
	if(!ImGui::Begin("Lua Console", &open, ImGuiWindowFlags_NoSavedSettings)){
		ImGui::End();
		if(!open)
			s_open = false;
		return;
	}
	ImVec2 pos = ImGui::GetWindowPos();
	ImVec2 size = ImGui::GetWindowSize();
	s_x = (int32)pos.x;
	s_y = (int32)pos.y;
	s_width = (int32)size.x;
	s_height = (int32)size.y;

	float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
	ImGui::BeginChild("lines", ImVec2(0.0f, -footer), false, ImGuiWindowFlags_HorizontalScrollbar);

	// Follow new output. The count is what says there is something new: by the
	// time this runs the content has already grown, so the scroll position can
	// no longer tell whether the view was at the bottom. The scroll is set on
	// the last line instead of through SetScrollY, which would still be one
	// line behind because the child's content size is only final at EndChild.
	static size_t drawnLines = 0;
	bool follow = s_scrollToBottom || drawnLines != s_lines.size();
	drawnLines = s_lines.size();

	for(size_t i = 0; i < s_lines.size(); i++){
		if(s_lines[i].error)
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.40f, 1.0f));
		else if(s_lines[i].text.size() > 0 && s_lines[i].text[0] == '>')
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.75f, 1.0f, 1.0f));
		else if(s_lines[i].text.size() > 0 && s_lines[i].text[0] == '<')
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.65f, 0.95f, 0.65f, 1.0f));
		else
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.85f, 0.85f, 1.0f));

		ImGui::TextUnformatted(s_lines[i].text.c_str());
		ImGui::PopStyleColor();

		if(follow && i + 1 == s_lines.size())
			ImGui::SetScrollHereY(1.0f);
	}
	s_scrollToBottom = false;
	ImGui::EndChild();

	// Up and down walk the history while the line is focused, tab completes.
	bool run = false;
	if(s_focusInput){
		ImGui::SetKeyboardFocusHere();
		s_focusInput = false;
	}
	ImGui::SetNextItemWidth(-52.0f);
	// the hint is what makes the line visible: it is the same colour as the
	// window otherwise
	if(ImGui::InputTextWithHint("##input", "command, try `help` - or `lua 1+2`",
	                           s_input, sizeof(s_input),
	                           ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways,
	                           InputCallback, nil))
		run = true;

	if(ImGui::IsItemFocused()){
		if(ImGui::IsKeyPressed(ImGuiKey_Tab, false))
			CompleteInput();
		if(ImGui::IsKeyPressed(ImGuiKey_UpArrow, false) && !s_history.empty()){
			if(s_historyAt < 0) s_historyAt = (int32)s_history.size() - 1;
			else if(s_historyAt > 0) s_historyAt--;
			SetInput(s_history[s_historyAt].c_str());
		}
		if(ImGui::IsKeyPressed(ImGuiKey_DownArrow, false)){
			if(s_historyAt >= 0 && s_historyAt < (int32)s_history.size() - 1){
				s_historyAt++;
				SetInput(s_history[s_historyAt].c_str());
			}else{
				s_historyAt = -1;
				SetInput("");
			}
		}
	}

	ImGui::SameLine();
	if(ImGui::Button("Run"))
		run = true;

	if(run && s_input[0] != '\0')
		RunInput();

	ImGui::End();
	if(!open)
		s_open = false;
}
