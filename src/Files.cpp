#include "Viewer.h"

#include <shlobj.h>
#include <shlwapi.h>
#include <algorithm>
#include <utility>

namespace {
std::wstring FolderOf(const std::wstring& path) {
    return path.substr(0, path.find_last_of(L"\\/") + 1);
}

bool Same(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

std::vector<std::wstring> Neighbors(const std::wstring& path) {
    const auto folder = FolderOf(path);
    std::vector<std::wstring> files{path};
    WIN32_FIND_DATAW entry;
    HANDLE find = FindFirstFileExW((folder + L"*").c_str(), FindExInfoBasic, &entry,
                                   FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) return files;
    do {
        if (entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))
            continue;
        if (IsPhotoPath(entry.cFileName) && !Same(folder + entry.cFileName, path))
            files.push_back(folder + entry.cFileName);
    } while (FindNextFileW(find, &entry));
    FindClose(find);
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return StrCmpLogicalW(a.c_str(), b.c_str()) < 0;
    });
    return files;
}
}

std::wstring Viewer::ChoosePath(bool save) {
    ComPtr<IFileDialog> dialog;
    const auto& type = save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
    if (FAILED(CoCreateInstance(type, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
    const COMDLG_FILTERSPEC images[] = {
        {L"Photos", L"*.jpg;*.jpeg;*.jpe;*.jfif;*.png;*.bmp;*.tif;*.tiff;*.gif;*.webp;*.heic;*.heif;*.avif"},
        {L"All files", L"*.*"}
    };
    const COMDLG_FILTERSPEC formats[] = {
        {L"PNG", L"*.png"}, {L"JPEG", L"*.jpg;*.jpeg"}, {L"Bitmap", L"*.bmp"}, {L"TIFF", L"*.tif;*.tiff"}
    };
    if (!path.empty()) {
        ComPtr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(FolderOf(path).c_str(), nullptr, IID_PPV_ARGS(&folder))))
            dialog->SetFolder(folder.Get());
    }
    if (save) {
        dialog->SetTitle(L"Save a copy");
        dialog->SetFileTypes(ARRAYSIZE(formats), formats);
        const bool jpeg = PathMatchSpecW(path.c_str(), L"*.jpg;*.jpeg;*.jpe;*.jfif") != FALSE;
        dialog->SetFileTypeIndex(jpeg ? 2 : 1);
        dialog->SetDefaultExtension(jpeg ? L"jpg" : L"png");
        std::wstring name = PathFindFileNameW(path.c_str());
        dialog->SetFileName((name.substr(0, name.find_last_of(L'.')) + L" - edited").c_str());
    } else {
        dialog->SetTitle(L"Open photo");
        dialog->SetFileTypes(ARRAYSIZE(images), images);
    }
    ComPtr<IShellItem> item;
    PWSTR filename = nullptr;
    if (FAILED(dialog->Show(window)) || FAILED(dialog->GetResult(&item)) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &filename))) return {};
    std::wstring selected(filename);
    CoTaskMemFree(filename);
    return selected;
}

void Viewer::Open(std::wstring destination) {
    if (worker.joinable()) return;
    if (Dirty()) {
        int choice = MessageBoxW(window, L"Save a copy of your edits before leaving this photo?",
                                 L"BPTView", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (choice == IDCANCEL) return;
        if (choice == IDYES) {
            afterSave = std::move(destination);
            Save(false);
            if (!worker.joinable()) afterSave.reset();
            return;
        }
    }
    ContinueTo(std::move(destination));
}

void Viewer::ContinueTo(std::wstring destination) {
    if (destination.empty()) DestroyWindow(window);
    else StartFile(std::move(destination), false);
}

void Viewer::Save(bool replace) {
    if (replace) {
        if (photo.frameCount > 1 || !CanSavePhoto(path)) return;
        const auto question = std::wstring(L"Replace “") + PathFindFileNameW(path.c_str()) +
            L"” with the edited photo?\n\nThis removes the original image and its metadata. "
            L"JPEG photos are recompressed.";
        if (MessageBoxW(window, question.c_str(), L"Replace original",
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) != IDYES) return;
        StartFile(path, true);
        return;
    }
    auto destination = ChoosePath(true);
    if (destination.empty()) return;
    if (Same(path, destination) || !CanSavePhoto(destination)) {
        MessageBoxW(window, L"Choose a different file name ending in .png, .jpg, .bmp or .tif.",
                    L"Save a copy", MB_OK | MB_ICONINFORMATION);
        return;
    }
    StartFile(std::move(destination), true);
}

void Viewer::StartFile(std::wstring destination, bool save) {
    pending = std::make_shared<FileJob>();
    pending->path = std::move(destination);
    pending->saving = save;
    if (save) pending->photo = photo;
    // A slow read must be able to outlive the window without accessing the viewer.
    worker = std::thread([request = pending, hwnd = window, edit = edit] {
        auto& job = *request;
        job.result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(job.result)) {
            job.result = job.saving ? SavePhoto(job.photo, edit.crop, edit.turns, job.path)
                                    : LoadPhoto(job.path, job.photo);
            CoUninitialize();
        }
        PostMessageW(hwnd, fileReady, 0, 0);
    });
    Refresh();
}

void Viewer::FinishFile() {
    worker.join();
    auto job = std::move(*pending);
    pending.reset();
    auto next = std::exchange(afterSave, std::nullopt);
    if (FAILED(job.result)) {
        if (!job.saving && !Same(job.path, path)) {
            // Don't let a broken file block navigation to the photos beyond it.
            files.erase(std::remove(files.begin(), files.end(), job.path), files.end());
        }
        std::wstring error = job.saving ? L"Couldn’t save this photo. Check the folder permissions and free space."
                                        : L"Couldn’t open this photo. The file may be damaged or need a Windows image codec.";
        error += L"\n\n" + job.path;
        MessageBoxW(window, error.c_str(), L"BPTView", MB_OK | MB_ICONERROR);
    } else {
        if (!job.saving) {
            bitmap.Reset();
            photo = std::move(job.photo);
            drawing = false;
            copied = false;
            playing = photo.gif && photo.frameCount > 1;
            UINT w, h;
            photo.pixels->GetSize(&w, &h);
            edit = {{0, 0, LONG(w), LONG(h)}, photo.turns};
            view.SetEdit(edit);
        } else {
            photo.frameCount = 1;
        }
        saved = edit;
        savedMarks = photo.marks.size();
        history.clear();
        redo.clear();
        path = std::move(job.path);
    }
    index = std::find(files.begin(), files.end(), path) - files.begin();
    if (SUCCEEDED(job.result) && (job.saving || index == files.size())) {
        index = 0;
        files.clear();
        pendingFolder = Prepare(folderReady, [file = path] { return Neighbors(file); });
    }
    Refresh();
    if (next && SUCCEEDED(job.result)) ContinueTo(std::move(*next));
}

void Viewer::FinishFolder() {
    // A previous folder may finish after another photo has been opened.
    if (!pendingFolder.valid() || pendingFolder.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    files = pendingFolder.get();
    index = std::find(files.begin(), files.end(), path) - files.begin();
    Layout();
    Repaint();
}

Viewer::~Viewer() {
    if (!worker.joinable()) return;
    if (pending->saving) {
        worker.join();
    } else {
        // Cancel blocked file I/O and let the process exit even if a codec is busy.
        CancelSynchronousIo(worker.native_handle());
        worker.detach();
    }
}
