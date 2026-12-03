# RESEARCH RECORD: заблокированные файлы и запущенные процессы

Дата: 2026-11-22. Статус: выводы внедрены в `main.cpp`, `path_guard.cpp`, `process_killer.cpp`, `file_remover.cpp`.

## Вопрос

Как в пользовательском C++ (без драйвера) удалить файл, который занят другим процессом, включая запущенный `.exe`, и при этом не завершить системные компоненты Windows?

## Почему это важно для ТЗ

Пункт 1 ТЗ требует «удаления запущенных процессов по их файловому пути», пункт 3 — чтобы расширения (`.jsx`, `.tsx`, `.html`, `.cpp`, `.exe`, Office) не мешали удалению. Без ответа на этот вопрос реализация осталась бы на старом `SHFileOperationW`, который падает на первом же занятом файле.

## Гипотезы

- H1: `SetFileInformationByHandle(FileDispositionInfoEx, POSIX_SEMANTICS)` позволяет удалить любой занятый файл без завершения процесса.
- H2: процесс-держатель можно надёжно найти через Restart Manager API, а не только сравнением пути `.exe`.
- H3: запущенный `.exe` нельзя удалить, пока жив его image-сегмент, значит завершение процесса обязательно.

## Условия экспериментов

Все файлы и исполняемые файлы создавались внутри `D:\Nexus\Projects\Laboratory\.tmp\poc`. Помощник `sleeper.exe` открывал файл через `CreateFileA(..., dwShareMode = 0, ...)`, то есть без `FILE_SHARE_DELETE`. Проверялись три состояния: (1) занятый data-файл, (2) запущенный `.exe`, (3) тот же файл после завершения держателя.

## Результаты

| Сценарий | Вызов | Результат |
| --- | --- | --- |
| Файл с эксклюзивной блокировкой | `DeleteFileW` | FAIL, `ERROR_SHARING_VIOLATION` (32) |
| Файл с эксклюзивной блокировкой | `CreateFileW(DELETE)` | FAIL, 32 — POSIX-флаг не помогает, если держатель не выдал `FILE_SHARE_DELETE` |
| Запущенный `sleeper.exe` как файл | `DeleteFileW` | FAIL, `ERROR_ACCESS_DENIED` (5) |
| Запущенный `sleeper.exe` как файл | `SetFileInformationByHandle(FileDispositionInfoEx)` | FAIL, 5 — image-сегмент используется |
| Поиск держателя | `RmStartSession` → `RmRegisterResources` → `RmGetList` | Найден `sleeper.exe`, pid 14868, `ApplicationType = RmConsole` (5); первый `RmGetList` вернул 234 (`ERROR_MORE_DATA`) — ожидаемо |
| После `TerminateProcess` | `SetFileInformationByHandle(POSIX)` | OK, файл исчез (`GetFileAttributes` → `INVALID_FILE_ATTRIBUTES`) |

H1 **опровергнута** как универсальный метод, H2 и H3 **подтверждены**. Практический вывод: нужен комбинированный алгоритм — сначала найти и завершить процессы, затем удалять. POSIX-флаг остаётся полезным fallback-ом для файлов, открытых с `FILE_SHARE_DELETE`, и для read-only атрибута.

## Источники

- Microsoft Learn, `QueryFullProcessImageNameW function (winbase.h)`: https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-queryfullprocessimagenamew — открыт 2026-11-22. Подтверждает получение полного пути образа процесса.
- Microsoft Learn, `SetFileInformationByHandle function (fileapi.h)`: https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-setfileinformationbyhandle — открыт 2026-11-22. Подтверждает, что для `FILE_DISPOSITION_INFO` нужен доступ `DELETE`.
- Microsoft Learn, `Restartmanager.h header`: https://learn.microsoft.com/en-us/windows/win32/api/restartmanager/ — открыт 2026-11-22. Подтверждает состав API: `RmStartSession`, `RmRegisterResources`, `RmGetList` возвращает список приложений и служб, использующих зарегистрированные ресурсы.
- Локальные заголовки Windows SDK `winbase.h` (строки 9161-9167) и `minwinbase.h` (строка 203): определяют `FILE_DISPOSITION_FLAG_*` и `FileDispositionInfoEx`. Прямые URL вида `.../ns-winbase-file_disposition_info_ex` вернули 404, поэтому как проверенные не цитируются.

## Дополнение (2026-12-01): авто-повышение прав

Решение: проверять `GetTokenInformation(TokenElevation)`; если токен не повышен — перезапускать себя же через `ShellExecuteExW` с глаголом `runas` и служебным флагом `--elevated`, чтобы исключить повторный запрос UAC в дочернем процессе. Если повышение невозможно (UAC выключен, нет прав администратора, пользователь отказал), утилита продолжает работу с текущими правами и выводит предупреждение.

- Microsoft Learn, `ShellExecuteExW function (shellapi.h)`: https://learn.microsoft.com/en-us/windows/win32/api/shellapi/nf-shellapi-shellexecuteexw — открыт 2026-12-01. Подтверждает, что при отказе пользователя функция возвращает FALSE с `ERROR_CANCELLED`; рекомендует инициализировать COM перед вызовом (реализовано через `CoInitializeEx`).
- Microsoft Learn, `GetTokenInformation function (securitybaseapi.h)`: https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-gettokeninformation — открыт 2026-12-01. Подтверждает класс `TokenElevation`, библиотеку `Advapi32.lib`.

Проверка в автоматических тестах: разбор служебных флагов и экранирование аргументов (юнит-тест); сам интерактивный UAC-диалог не автоматизирован и не был подтверждён в этой сессии.

## Дополнение (2026-12-03): защита TrustedInstaller и флаг `--take-ownership`

Проверка `C:\Program Files\Internet Explorer` показала, что одного повышения прав недостаточно. Владелец папки и файлов — `NT SERVICE\TrustedInstaller`; наследование ACL отключено, а у `BUILTIN\Administrators` на дочерние файлы есть только `ReadAndExecute`. Поэтому `CreateFileW(..., DELETE, ...)` возвращает `ERROR_ACCESS_DENIED` (5) даже в elevated-процессе.

Решение: явный флаг `--take-ownership`. Для каждого элемента, который не удалось удалить (или перечислить), утилита:

1. включает `SeTakeOwnershipPrivilege` и `SeRestorePrivilege` в своём токене (best-effort);
2. меняет владельца на текущего пользователя через `SetNamedSecurityInfoW(OWNER_SECURITY_INFORMATION)`;
3. удаляет прежние ACE текущего пользователя и добавляет `GENERIC_ALL` через `SetEntriesInAclW` + `SetNamedSecurityInfoW(DACL_SECURITY_INFORMATION)`;
4. повторяет удаление.

Без флага ACL не меняются. Флаг не отменяет защиту `C:\Windows`, корней дисков и device-путей из `path_guard`.

- Microsoft Learn, `SetNamedSecurityInfoW function (aclapi.h)`: https://learn.microsoft.com/en-us/windows/win32/api/aclapi/nf-aclapi-setnamedsecurityinfow — подтверждает установку owner/DACL.
- Microsoft Learn, `SetEntriesInAclW function (aclapi.h)`: https://learn.microsoft.com/en-us/windows/win32/api/aclapi/nf-aclapi-setentriesinaclw — подтверждает построение нового ACL с `SET_ACCESS`.
- Microsoft Learn, `AdjustTokenPrivileges function (securitybaseapi.h)`: https://learn.microsoft.com/en-us/windows/win32/api/securitybaseapi/nf-securitybaseapi-adjusttokenprivileges — подтверждает включение привилегий токена.

Проверка: интеграционный тест создаёт файл с ACL `Users:(RX)`; без флага удаление возвращает код 1 и файл остаётся, с `--take-ownership` файл удаляется. Реальная папка `C:\Program Files\Internet Explorer` в автотестах не удалялась.

## Ограничения и открытые вопросы

- Эксперимент проведён на одном хосте (Windows, clang 22.1.8, SDK 10.0.26100.0) и не доказывает поведение на других версиях Windows и файловых системах.
- Удаление «насовсем» в текущей реализации означает unlink без корзины, **без перезаписи содержимого**. Надёжное стирание данных на SSD/NTFS — отдельная задача; в ТЗ явно не описано, требуется подтверждение.
- Защита путей реализована ровно по ТЗ: `C:\Windows` и всё внутри, корни дисков, device-пути. Расширение списка (например, `Program Files`) не сделано — это изменило бы разрешённое ТЗ поведение.
- Службы, не являющиеся компонентами Windows, завершаются как обычные процессы; реестр служб не трогается. Если служба настроена на автоперезапуск, файл может появиться снова — нужно отдельное решение, если это требуется.
- Автоповышение прав реализовано как best-effort; интерактивный UAC-диалог не автоматизирован и в этой сессии не подтверждался. При невозможности повышения выдаётся предупреждение и работа продолжается с текущими правами.
