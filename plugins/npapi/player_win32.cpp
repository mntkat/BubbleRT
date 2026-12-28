#include "player_win32.h"

#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <wincrypt.h>

#include <math.h>
#include <stdio.h>

static const size_t OUTPUT_KEPT = 4096;
static const DWORD GESTURE_MS = 1000;
static const DWORD QUIT_MS = 4000; // the app ends itself after 2 seconds

// ------------------------------------------------------------------ the sandbox

// What the Windows SDK of Visual C++ 2008 does not have. All of it is looked up, so that the plugin
// still loads where there are no AppContainers (before Windows 8), and says so.
struct SecurityCapabilities {
	PSID container;
	PSID_AND_ATTRIBUTES capabilities;
	DWORD capability_count;
	DWORD reserved;
};
struct StartupInfo {
	STARTUPINFOW info;
	void *attributes;
};
static const DWORD EXTENDED_STARTUP = 0x00080000;
static const DWORD_PTR ATTRIBUTE_HANDLES = 0x00020002;
static const DWORD_PTR ATTRIBUTE_MITIGATIONS = 0x00020007;
static const DWORD_PTR ATTRIBUTE_CAPABILITIES = 0x00020009;
// No DLLs that hook into every program, and none from other computers or that a sandboxed program wrote.
static const ULONGLONG MITIGATIONS = (1ULL << 32) | (1ULL << 52) | (1ULL << 56);

typedef HRESULT(WINAPI *CreateContainer)(PCWSTR, PCWSTR, PCWSTR, PSID_AND_ATTRIBUTES, DWORD, PSID *);
typedef HRESULT(WINAPI *DeriveContainer)(PCWSTR, PSID *);
typedef BOOL(WINAPI *InitializeAttributes)(void *, DWORD, DWORD, PSIZE_T);
typedef BOOL(WINAPI *UpdateAttribute)(void *, DWORD, DWORD_PTR, PVOID, SIZE_T, PVOID, PSIZE_T);
typedef void(WINAPI *DeleteAttributes)(void *);

static CreateContainer create_container;
static DeriveContainer derive_container;
static InitializeAttributes initialize_attributes;
static UpdateAttribute update_attribute;
static DeleteAttributes delete_attributes;

static bool find_functions() {
	WCHAR path[MAX_PATH + 16];
	UINT n = GetSystemDirectoryW(path, MAX_PATH);
	if (!n || n >= MAX_PATH) {
		return false;
	}
	lstrcatW(path, L"\\userenv.dll");
	HMODULE userenv = LoadLibraryW(path), kernel = GetModuleHandleW(L"kernel32.dll");
	if (userenv) {
		create_container = (CreateContainer)GetProcAddress(userenv, "CreateAppContainerProfile");
		derive_container = (DeriveContainer)GetProcAddress(userenv, "DeriveAppContainerSidFromAppContainerName");
	}
	initialize_attributes = (InitializeAttributes)GetProcAddress(kernel, "InitializeProcThreadAttributeList");
	update_attribute = (UpdateAttribute)GetProcAddress(kernel, "UpdateProcThreadAttribute");
	delete_attributes = (DeleteAttributes)GetProcAddress(kernel, "DeleteProcThreadAttributeList");
	return create_container && derive_container && initialize_attributes && update_attribute && delete_attributes;
}

static std::wstring hex(const BYTE *p_bytes, DWORD p_count) {
	std::wstring text;
	for (DWORD i = 0; i < p_count; i++) {
		text += L"0123456789abcdef"[p_bytes[i] >> 4];
		text += L"0123456789abcdef"[p_bytes[i] & 15];
	}
	return text;
}

// A site's apps share a container, and no other site's do. It is made the first time, as Windows starts
// no process in one that it does not know.
static PSID container_of(const std::string &p_site) {
	HCRYPTPROV provider = 0;
	HCRYPTHASH hash = 0;
	BYTE digest[32];
	DWORD size = sizeof(digest);
	PSID sid = NULL;
	if (CryptAcquireContextW(&provider, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) &&
			CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash) &&
			CryptHashData(hash, (const BYTE *)p_site.data(), (DWORD)p_site.size(), 0) &&
			CryptGetHashParam(hash, HP_HASHVAL, digest, &size, 0)) {
		// A container's name has at most 64 characters.
		std::wstring name = L"BubbleRT.Web." + hex(digest, 20);
		const HRESULT exists = HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
		HRESULT result = E_FAIL;
		// Another process may be making the same one just now, which fails here in other ways.
		for (int tries = 0; tries < 10 && FAILED(result) && result != exists; tries++) {
			if (tries) {
				Sleep(20);
			}
			result = create_container(name.c_str(), L"BubbleRT web apps", L"BubbleRT apps of one web site", NULL, 0, &sid);
		}
		if (FAILED(result) && (result != exists || FAILED(derive_container(name.c_str(), &sid)))) {
			sid = NULL;
		}
	}
	if (hash) {
		CryptDestroyHash(hash);
	}
	if (provider) {
		CryptReleaseContext(provider, 0);
	}
	return sid;
}

// Lets a container (or all of them) use a folder and what is in it, unless it may already.
static bool allow(const std::wstring &p_folder, PSID p_sid, DWORD p_rights) {
	PACL acl = NULL, changed = NULL;
	PSECURITY_DESCRIPTOR descriptor = NULL;
	std::wstring path = p_folder;
	bool ok = false;
	if (GetNamedSecurityInfoW(&path[0], SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &acl, NULL, &descriptor) !=
			ERROR_SUCCESS) {
		return false;
	}
	for (DWORD i = 0; acl && i < acl->AceCount; i++) {
		ACCESS_ALLOWED_ACE *ace;
		const DWORD inherit = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
		if (GetAce(acl, i, (LPVOID *)&ace) && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
				(ace->Header.AceFlags & (inherit | INHERIT_ONLY_ACE)) == inherit && (ace->Mask & p_rights) == p_rights &&
				EqualSid((PSID)&ace->SidStart, p_sid)) {
			ok = true;
		}
	}
	if (!ok) {
		EXPLICIT_ACCESSW access;
		ZeroMemory(&access, sizeof(access));
		access.grfAccessPermissions = p_rights;
		access.grfAccessMode = GRANT_ACCESS;
		access.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
		access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
		access.Trustee.ptstrName = (LPWSTR)p_sid;
		ok = SetEntriesInAclW(1, &access, acl, &changed) == ERROR_SUCCESS &&
				SetNamedSecurityInfoW(&path[0], SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, changed, NULL) == ERROR_SUCCESS;
	}
	LocalFree(changed);
	LocalFree(descriptor);
	return ok;
}

static bool allow_runtime(const std::wstring &p_runtime) {
	PSID all = NULL; // every app package, which may read Windows and Program Files too
	bool ok = ConvertStringSidToSidW(L"S-1-15-2-1", &all) && allow(p_runtime, all, FILE_GENERIC_READ | FILE_GENERIC_EXECUTE);
	LocalFree(all);
	return ok;
}

// ------------------------------------------------------------------ files

static bool make_folders(const std::wstring &p_path) {
	DWORD attributes = GetFileAttributesW(p_path.c_str());
	if (attributes != INVALID_FILE_ATTRIBUTES) {
		return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	}
	size_t slash = p_path.rfind(L'\\');
	if (slash == std::wstring::npos || !make_folders(p_path.substr(0, slash))) {
		return false;
	}
	return CreateDirectoryW(p_path.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

void remove_folder(const std::wstring &p_path) {
	WIN32_FIND_DATAW found;
	HANDLE find = FindFirstFileW((p_path + L"\\*").c_str(), &found);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			std::wstring name = found.cFileName, path = p_path + L"\\" + name;
			if (name == L"." || name == L"..") {
				continue;
			}
			if (found.dwFileAttributes & FILE_ATTRIBUTE_READONLY) {
				SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
			}
			if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
				DeleteFileW(path.c_str());
			} else if (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
				RemoveDirectoryW(path.c_str());
			} else {
				remove_folder(path);
			}
		} while (FindNextFileW(find, &found));
		FindClose(find);
	}
	RemoveDirectoryW(p_path.c_str());
}

std::wstring make_temp_folder() {
	WCHAR base[MAX_PATH + 1];
	BYTE random[8];
	HCRYPTPROV provider = 0;
	DWORD n = GetTempPathW(MAX_PATH, base);
	if (!n || n >= MAX_PATH || !CryptAcquireContextW(&provider, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
		return std::wstring();
	}
	BOOL ok = CryptGenRandom(provider, sizeof(random), random);
	CryptReleaseContext(provider, 0);
	std::wstring path = std::wstring(base) + L"bubblert-web." + hex(random, sizeof(random));
	return ok && CreateDirectoryW(path.c_str(), NULL) ? path : std::wstring();
}

// The runtime reads paths in the system's code page. A short name is in any of them.
static std::wstring plain_path(const std::wstring &p_path) {
	BOOL lost = FALSE;
	WCHAR path[MAX_PATH];
	WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, p_path.c_str(), -1, NULL, 0, NULL, &lost);
	DWORD n = lost ? GetShortPathNameW(p_path.c_str(), path, MAX_PATH) : 0;
	return n && n < MAX_PATH ? std::wstring(path) : p_path;
}

// ------------------------------------------------------------------ the process

static std::wstring quoted(const std::wstring &p_argument) {
	std::wstring text = L"\"";
	size_t slashes = 0;
	for (size_t i = 0; i < p_argument.size(); i++) {
		if (p_argument[i] == L'\\') {
			slashes++;
		} else {
			// Backslashes only count as escapes before a quote.
			if (p_argument[i] == L'"') {
				text.append(slashes + 1, L'\\');
			}
			slashes = 0;
		}
		text += p_argument[i];
	}
	text.append(slashes, L'\\');
	return text + L"\"";
}

static std::wstring variable(const WCHAR *p_name, const std::wstring &p_value) {
	return std::wstring(p_name) + L"=" + p_value + std::wstring(1, L'\0');
}

static std::wstring same_variable(const WCHAR *p_name) {
	WCHAR value[1024];
	DWORD n = GetEnvironmentVariableW(p_name, value, 1024);
	return n && n < 1024 ? variable(p_name, value) : std::wstring();
}

static void close(HANDLE &r_handle) {
	if (r_handle) {
		CloseHandle(r_handle);
	}
	r_handle = NULL;
}

// The app's copy of a handle, with only the given rights (0 for the same).
static HANDLE inheritable(HANDLE p_handle, DWORD p_rights) {
	HANDLE copy = NULL, self = GetCurrentProcess();
	DuplicateHandle(self, p_handle, self, &copy, p_rights, TRUE, p_rights ? 0 : DUPLICATE_SAME_ACCESS);
	return copy;
}

// Starts it suspended, in the container, with nothing of the browser's but the given handles.
static bool start_process(const std::wstring &p_program, std::wstring p_command, std::wstring p_environment,
		const std::wstring &p_folder, PSID p_container, HANDLE *p_handles, DWORD p_count, HANDLE p_input, HANDLE p_output,
		PROCESS_INFORMATION &r_process) {
	SecurityCapabilities capabilities = { p_container, NULL, 0, 0 };
	bool ok = false;
	// Older versions of Windows do not know all the mitigations.
	for (int attempt = 0; attempt < 2 && !ok; attempt++) {
		ULONGLONG mitigations = MITIGATIONS;
		DWORD count = attempt ? 2 : 3;
		SIZE_T size = 0;
		initialize_attributes(NULL, count, 0, &size);
		std::vector<BYTE> attributes(size + 1);
		StartupInfo startup;
		ZeroMemory(&startup, sizeof(startup));
		startup.info.cb = sizeof(startup);
		startup.info.dwFlags = STARTF_USESTDHANDLES;
		startup.info.hStdInput = p_input;
		startup.info.hStdOutput = startup.info.hStdError = p_output;
		startup.attributes = &attributes[0];
		if (!initialize_attributes(startup.attributes, count, 0, &size)) {
			return false;
		}
		// The process must not start without the container, so everything but the mitigations has to work.
		ok = update_attribute(startup.attributes, 0, ATTRIBUTE_CAPABILITIES, &capabilities, sizeof(capabilities), NULL, NULL) &&
				update_attribute(startup.attributes, 0, ATTRIBUTE_HANDLES, p_handles, p_count * sizeof(HANDLE), NULL, NULL) &&
				(attempt ||
						update_attribute(startup.attributes, 0, ATTRIBUTE_MITIGATIONS, &mitigations, sizeof(mitigations), NULL, NULL)) &&
				CreateProcessW(p_program.c_str(), &p_command[0], NULL, NULL, TRUE,
						CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | DETACHED_PROCESS | EXTENDED_STARTUP, &p_environment[0],
						p_folder.c_str(), &startup.info, &r_process);
		delete_attributes(startup.attributes);
	}
	return ok;
}

// One process, that keeps its hands off the clipboard, the display's settings and other programs' windows.
static bool confine(HANDLE p_process) {
	HANDLE job = CreateJobObjectW(NULL, NULL);
	JOBOBJECT_BASIC_LIMIT_INFORMATION limits;
	JOBOBJECT_BASIC_UI_RESTRICTIONS restrictions;
	ZeroMemory(&limits, sizeof(limits));
	limits.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
	limits.ActiveProcessLimit = 1;
	restrictions.UIRestrictionsClass = JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS | JOB_OBJECT_UILIMIT_EXITWINDOWS |
			JOB_OBJECT_UILIMIT_GLOBALATOMS | JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
			JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_WRITECLIPBOARD;
	bool ok = job && SetInformationJobObject(job, JobObjectBasicLimitInformation, &limits, sizeof(limits)) &&
			SetInformationJobObject(job, JobObjectBasicUIRestrictions, &restrictions, sizeof(restrictions)) &&
			AssignProcessToJobObject(job, p_process);
	if (job) {
		CloseHandle(job); // it lives as long as the process
	}
	return ok;
}

Player::Player() :
		references(1), owner(NULL), running(false), exit_code(0), memory(NULL), sent(NULL), received(NULL), stopping(NULL),
		lifeline(NULL), output(NULL), process(NULL), reader(NULL), shared(NULL), written(0), read(0), width(1), height(1),
		dpi(96), shown(false), current(-1), frame_width(0), frame_height(0), unit_width(0), unit_height(0), gesture(0),
		gestured(false), cursor(LoadCursor(NULL, IDC_ARROW)) {
	InitializeCriticalSection(&lock);
}

Player::~Player() {
	if (shared) {
		UnmapViewOfFile(shared);
	}
	close(memory);
	close(sent);
	close(received);
	close(stopping);
	close(lifeline);
	close(output);
	close(process);
	close(reader);
	DeleteCriticalSection(&lock);
}

Player *Player::create(PlayerOwner *p_owner, int p_width, int p_height, int p_dpi) {
	Player *player = new Player;
	player->owner = p_owner;
	player->memory = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE | SEC_RESERVE, 0, (DWORD)EMBED_MEMORY_BYTES, NULL);
	player->sent = CreateEventW(NULL, FALSE, FALSE, NULL);
	player->received = CreateEventW(NULL, FALSE, FALSE, NULL);
	player->stopping = CreateEventW(NULL, TRUE, FALSE, NULL);
	if (player->memory) {
		player->shared = (EmbedShared *)MapViewOfFile(player->memory, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, EMBED_MEMORY_BYTES);
	}
	if (!player->sent || !player->received || !player->stopping || !player->shared ||
			!VirtualAlloc(player->shared, EMBED_HEADER_BYTES, MEM_COMMIT, PAGE_READWRITE)) {
		player->release();
		return NULL;
	}
	player->shared->version = EMBED_VERSION;
	player->resize(p_width, p_height, p_dpi);
	return player;
}

void Player::release() {
	if (InterlockedDecrement(&references) == 0) {
		delete this;
	}
}

bool Player::start(const std::wstring &p_runtime, const std::wstring &p_app, const std::string &p_site, const std::wstring &p_data,
		const std::wstring &p_temp, const std::vector<std::wstring> &p_arguments, std::string &r_error) {
	if (!find_functions()) {
		r_error = "Apps in web pages need Windows 8 or later.";
		return false;
	}
	r_error = "BubbleRT could not start.";
	PSID container = container_of(p_site);
	const DWORD change = FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE;
	if (!container || !make_folders(p_data) || !allow(p_data, container, change) || !allow(p_temp, container, change) ||
			!allow_runtime(p_runtime)) {
		if (container) {
			FreeSid(container);
		}
		r_error = "BubbleRT could not prepare its sandbox.";
		return false;
	}

	HANDLE life_read = NULL, output_write = NULL;
	CreatePipe(&life_read, &lifeline, NULL, 0);
	CreatePipe(&output, &output_write, NULL, 0);
	SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
	HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, NULL);
	HANDLE handles[] = {
		inheritable(memory, FILE_MAP_READ | FILE_MAP_WRITE), inheritable(sent, SYNCHRONIZE),
		inheritable(received, EVENT_MODIFY_STATE), inheritable(life_read, 0), inheritable(output_write, 0),
		input == INVALID_HANDLE_VALUE ? NULL : input
	};
	const DWORD count = sizeof(handles) / sizeof(handles[0]);
	close(life_read);
	close(output_write);

	std::wstring runtime = plain_path(p_runtime), folder = plain_path(p_temp);
	std::wstring app = folder + p_app.substr(p_app.rfind(L'\\'));
	std::wstring program = p_runtime + L"\\BubbleRT.exe";
	std::wstring command = quoted(program) + L" --embed run " + quoted(app) + L" --";
	for (size_t i = 0; i < p_arguments.size(); i++) {
		command += L" " + quoted(p_arguments[i]);
	}
	command += L'\0';
	WCHAR values[64], system[MAX_PATH];
	wsprintfW(values, L"%x %x %x %x", (unsigned)(ULONG_PTR)handles[0], (unsigned)(ULONG_PTR)handles[1],
			(unsigned)(ULONG_PTR)handles[2], (unsigned)(ULONG_PTR)handles[3]);
	if (!GetSystemDirectoryW(system, MAX_PATH)) {
		system[0] = 0;
	}
	// In alphabetical order, as Windows wants it.
	std::wstring environment = variable(L"BUBBLERT_EMBED", values) + variable(L"BUBBLERT_TEMP_DIR", folder) +
			variable(L"BUBBLERT_USER_DIR", plain_path(p_data)) + variable(L"LOCALAPPDATA", folder) + variable(L"PATH", system) +
			same_variable(L"SystemDrive") + same_variable(L"SystemRoot") + variable(L"TEMP", folder) + variable(L"TMP", folder) +
			same_variable(L"windir") + std::wstring(1, L'\0');

	bool ok = lifeline && output;
	for (DWORD i = 0; i < count; i++) {
		ok = ok && handles[i];
	}
	PROCESS_INFORMATION info;
	ZeroMemory(&info, sizeof(info));
	ok = ok && start_process(program, command, environment, runtime, container, handles, count, handles[5], handles[4], info);
	for (DWORD i = 0; i < count; i++) {
		close(handles[i]);
	}
	FreeSid(container);
	if (!ok) {
		return false;
	}
	process = info.hProcess;
	// The threads run code of this DLL for as long as the process lives, so it must stay.
	HMODULE self;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)&watch_thread, &self);
	ok = confine(process);
	if (ok) {
		InterlockedIncrement(&references);
		reader = CreateThread(NULL, 0, read_thread, this, 0, NULL);
		if (!reader) {
			release();
			ok = false;
		}
	}
	if (ok) {
		running = true;
		InterlockedIncrement(&references);
		HANDLE thread = CreateThread(NULL, 0, watch_thread, this, 0, NULL);
		if (thread) {
			CloseHandle(thread);
		} else {
			release();
			running = ok = false;
		}
	}
	if (ok) {
		temp = p_temp;
		ok = ResumeThread(info.hThread) != (DWORD)-1;
	}
	CloseHandle(info.hThread);
	if (!ok) {
		TerminateProcess(process, 1);
	}
	return ok;
}

DWORD WINAPI Player::read_thread(LPVOID p_player) {
	Player *player = (Player *)p_player;
	player->read_output();
	player->release();
	return 0;
}

void Player::read_output() {
	char buffer[1024];
	DWORD n;
	while (ReadFile(output, buffer, sizeof(buffer), &n, NULL) && n) {
		EnterCriticalSection(&lock);
		printed.append(buffer, n);
		if (printed.size() > OUTPUT_KEPT) {
			printed.erase(0, printed.size() - OUTPUT_KEPT);
		}
		LeaveCriticalSection(&lock);
	}
}

DWORD WINAPI Player::watch_thread(LPVOID p_player) {
	Player *player = (Player *)p_player;
	player->watch();
	player->release();
	return 0;
}

// For as long as the process lives: says when there are messages, and cleans up after the process.
void Player::watch() {
	HANDLE both[] = { process, received, stopping };
	DWORD code = 1;
	for (;;) {
		DWORD which = WaitForMultipleObjects(3, both, FALSE, INFINITE);
		if (which == WAIT_OBJECT_0 + 1) {
			tell();
			continue;
		}
		if (which == WAIT_OBJECT_0 + 2 && WaitForSingleObject(process, QUIT_MS) != WAIT_OBJECT_0) {
			TerminateProcess(process, 1);
			WaitForSingleObject(process, QUIT_MS);
		}
		break;
	}
	// What it printed last. Not for long, in case another program got hold of the pipe.
	WaitForSingleObject(reader, 1000);
	GetExitCodeProcess(process, &code);
	// A virus scanner may still be looking at the package.
	for (int tries = 0; tries < 20 && GetFileAttributesW(temp.c_str()) != INVALID_FILE_ATTRIBUTES; tries++) {
		if (tries) {
			Sleep(100);
		}
		remove_folder(temp);
	}
	EnterCriticalSection(&lock);
	exit_code = (int)code;
	running = false;
	LeaveCriticalSection(&lock);
	tell();
}

void Player::tell() {
	EnterCriticalSection(&lock);
	if (owner) {
		owner->player_needs_update(); // the lock keeps the owner there
	}
	LeaveCriticalSection(&lock);
}

void Player::stop() {
	EmbedMessage m = { EMBED_QUIT };
	EnterCriticalSection(&lock);
	owner = NULL;
	LeaveCriticalSection(&lock);
	send(m);
	close(lifeline);
	SetEvent(stopping);
}

bool Player::is_running() {
	EnterCriticalSection(&lock);
	bool result = running;
	LeaveCriticalSection(&lock);
	return result;
}

int Player::get_exit_code() {
	EnterCriticalSection(&lock);
	int result = exit_code;
	LeaveCriticalSection(&lock);
	return result;
}

std::string Player::get_output() {
	EnterCriticalSection(&lock);
	std::string text = printed;
	LeaveCriticalSection(&lock);
	// Anything that is not UTF-8, as when a character was cut in the middle, is replaced.
	int n = text.empty() ? 0 : MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), NULL, 0);
	std::vector<WCHAR> wide(n + 1);
	MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), &wide[0], n);
	std::vector<char> utf8(n * 3 + 1);
	int size = n ? WideCharToMultiByte(CP_UTF8, 0, &wide[0], n, &utf8[0], (int)utf8.size(), NULL, NULL) : 0;
	return std::string(&utf8[0], size);
}

void Player::send(EmbedMessage &p_message) {
	// Never waits: an app that reads no events misses some.
	embed_ring_put(&shared->to_app, &written, &p_message);
	SetEvent(sent);
}

// ------------------------------------------------------------------ frames

static HCURSOR cursor_shape(int p_shape) {
	// Numbered as Godot's CursorShape.
	static const LPCTSTR shapes[] = {
		IDC_ARROW, IDC_IBEAM, IDC_HAND, IDC_CROSS, IDC_WAIT, IDC_APPSTARTING, IDC_ARROW, IDC_ARROW, IDC_NO, IDC_SIZENS,
		IDC_SIZEWE, IDC_SIZENESW, IDC_SIZENWSE, IDC_SIZEALL, IDC_SIZENS, IDC_SIZEWE, IDC_HELP
	};
	if (p_shape == -1) {
		return NULL;
	}
	bool known = p_shape >= 0 && p_shape < (int)(sizeof(shapes) / sizeof(shapes[0]));
	return LoadCursor(NULL, known ? shapes[p_shape] : IDC_ARROW);
}

bool Player::update() {
	bool changed = false;
	EmbedMessage m;
	// At most what fits, so that an app cannot keep the browser here.
	for (int i = 0; i < EMBED_RING && embed_ring_get(&shared->to_host, &read, &m); i++) {
		if (m.type == EMBED_FRAME) {
			if (m.a < 0 || m.a >= EMBED_SLOTS || m.a == current) {
				continue;
			}
			if (m.b < 1 || m.c < 1 || (unsigned __int64)m.b * (unsigned __int64)m.c * 4 > EMBED_SLOT_BYTES || !(m.x >= 1 && m.x <= 16384) ||
					!(m.y >= 1 && m.y <= 16384) || !embed_commit(shared, m.a, (size_t)m.b * m.c * 4)) {
				InterlockedExchange((volatile LONG *)&shared->slots[m.a], EMBED_SLOT_FREE);
				continue;
			}
			if (current >= 0) {
				InterlockedExchange((volatile LONG *)&shared->slots[current], EMBED_SLOT_FREE);
			}
			current = m.a;
			frame_width = m.b;
			frame_height = m.c;
			unit_width = m.x;
			unit_height = m.y;
			shown = changed = true;
		} else if (m.type == EMBED_CURSOR) {
			cursor = cursor_shape(m.a);
		} else if (m.type == EMBED_COPY) {
			copy();
		}
	}
	return changed;
}

// Where the app is in the area: as large as fits, in the middle.
void Player::place(RECT &r_rect) const {
	double w = width, h = height;
	if (unit_width >= 1 && unit_height >= 1) {
		double k = w / unit_width < h / unit_height ? w / unit_width : h / unit_height;
		w = unit_width * k;
		h = unit_height * k;
	}
	r_rect.left = (LONG)floor((width - w) / 2 + 0.5);
	r_rect.top = (LONG)floor((height - h) / 2 + 0.5);
	r_rect.right = r_rect.left + (LONG)floor(w + 0.5);
	r_rect.bottom = r_rect.top + (LONG)floor(h + 0.5);
	if (r_rect.right <= r_rect.left) {
		r_rect.right = r_rect.left + 1;
	}
	if (r_rect.bottom <= r_rect.top) {
		r_rect.bottom = r_rect.top + 1;
	}
}

void Player::draw(HDC p_dc) {
	BITMAPINFO info;
	RECT r;
	if (current < 0) {
		return;
	}
	place(r);
	ZeroMemory(&info, sizeof(info));
	info.bmiHeader.biSize = sizeof(info.bmiHeader);
	info.bmiHeader.biWidth = frame_width;
	info.bmiHeader.biHeight = -frame_height; // from the top down
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	bool same = r.right - r.left == frame_width && r.bottom - r.top == frame_height;
	SetStretchBltMode(p_dc, same ? COLORONCOLOR : HALFTONE);
	SetBrushOrgEx(p_dc, 0, 0, NULL);
	StretchDIBits(p_dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 0, 0, frame_width, frame_height,
			(const BYTE *)shared + EMBED_HEADER_BYTES + (size_t)current * EMBED_SLOT_BYTES, &info, DIB_RGB_COLORS, SRCCOPY);
}

static int clamped(int p_value, int p_most) {
	return p_value < 1 ? 1 : p_value > p_most ? p_most : p_value;
}

void Player::resize(int p_width, int p_height, int p_dpi) {
	EmbedMessage m = { EMBED_RESIZE };
	width = clamped(p_width, 16384);
	height = clamped(p_height, 16384);
	dpi = clamped(p_dpi, 960);
	// The app has units of 1/96 inch, like the page, and draws enough pixels for them.
	shared->width = clamped(MulDiv(width, 96, dpi), 16384);
	shared->height = clamped(MulDiv(height, 96, dpi), 16384);
	shared->scale = clamped((dpi + 95) / 96, 4);
	send(m);
}

// ------------------------------------------------------------------ input

static uint32_t modifiers() {
	return (GetKeyState(VK_SHIFT) < 0 ? 1 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 2 : 0) | (GetKeyState(VK_MENU) < 0 ? 4 : 0);
}

void Player::send_mouse(UINT p_message, int p_x, int p_y, int p_wheel) {
	EmbedMessage m = { EMBED_MOUSE };
	RECT r;
	if (p_message == WM_LBUTTONDOWN || p_message == WM_RBUTTONDOWN || p_message == WM_MBUTTONDOWN) {
		gesture = GetTickCount();
		gestured = true;
	}
	place(r);
	m.a = (int32_t)p_message;
	m.b = p_wheel;
	m.x = p_x;
	m.y = p_y;
	if (unit_width >= 1) {
		m.x = (p_x - r.left) * unit_width / (r.right - r.left);
		m.y = (p_y - r.top) * unit_height / (r.bottom - r.top);
	}
	m.mods = modifiers();
	send(m);
}

static void paste_into(char *p_out) {
	p_out[0] = 0;
	if (!OpenClipboard(NULL)) {
		return;
	}
	HANDLE data = GetClipboardData(CF_UNICODETEXT);
	const WCHAR *text = data ? (const WCHAR *)GlobalLock(data) : NULL;
	if (text) {
		if (!WideCharToMultiByte(CP_UTF8, 0, text, -1, p_out, EMBED_TEXT_BYTES, NULL, NULL)) {
			p_out[0] = 0; // it does not fit
		}
		GlobalUnlock(data);
	}
	CloseClipboard();
}

void Player::send_key(UINT p_message, WPARAM p_key, LPARAM p_info, WCHAR p_text) {
	EmbedMessage m = { EMBED_KEY };
	m.a = (int32_t)p_message;
	m.b = (int32_t)p_key;
	m.c = (int32_t)p_info;
	m.mods = modifiers();
	m.text[0] = p_text;
	if (p_message == WM_KEYDOWN || p_message == WM_SYSKEYDOWN) {
		gesture = GetTickCount();
		gestured = true;
		// The app gets what is on the clipboard only when the user pastes.
		if ((p_key == 'V' && (m.mods & 2)) || (p_key == VK_INSERT && (m.mods & 1))) {
			paste_into(shared->paste);
		}
	}
	send(m);
}

void Player::copy() {
	// Like a page's, an app's text only gets on the clipboard when the user has just done something.
	if (!gestured || GetTickCount() - gesture > GESTURE_MS) {
		return;
	}
	std::vector<char> text(shared->copy, shared->copy + EMBED_TEXT_BYTES);
	text.push_back(0);
	int n = MultiByteToWideChar(CP_UTF8, 0, &text[0], -1, NULL, 0);
	HGLOBAL data = n ? GlobalAlloc(GMEM_MOVEABLE, n * sizeof(WCHAR)) : NULL;
	WCHAR *wide = data ? (WCHAR *)GlobalLock(data) : NULL;
	if (!wide) {
		return;
	}
	MultiByteToWideChar(CP_UTF8, 0, &text[0], -1, wide, n);
	GlobalUnlock(data);
	// The clipboard needs an owner to be filled.
	HWND window = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
	bool kept = false;
	if (window && OpenClipboard(window)) {
		EmptyClipboard();
		kept = SetClipboardData(CF_UNICODETEXT, data) != NULL;
		CloseClipboard();
	}
	if (window) {
		DestroyWindow(window);
	}
	if (!kept) {
		GlobalFree(data);
	}
}

void Player::send_text(WCHAR p_unit) {
	EmbedMessage m = { EMBED_TEXT };
	m.text[0] = p_unit;
	send(m);
}

void Player::send_focus(bool p_focused) {
	EmbedMessage m = { EMBED_FOCUS };
	m.a = p_focused;
	send(m);
}
