#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QLocale>
#include <QHash>
#include <QString>
#include <QWidget>
#include <QLabel>

namespace Launcher::Multiplayer
{
    inline QString configuredLanguage()
    {
        QSettings prefs(QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("mt-launcher.ini"),QSettings::IniFormat);
        const auto choice=prefs.value("uiLanguage",QLocale::system().language()==QLocale::Russian?"ru":"en").toString();
        return choice=="ru"?"ru":"en";
    }
    inline QString& activeLanguage()
    {
        static QString language=configuredLanguage();
        return language;
    }
    inline QString mtTr(const char* source)
    {
        if (activeLanguage()!="ru") return QString::fromUtf8(source);
        static const QHash<QString,QString> dictionary{
            {QString::fromUtf8("Morrowind Together - Multiplayer"),QString::fromUtf8("Morrowind Together — Кооператив")},
            {QString::fromUtf8("Use the selected OpenMW content profile. Connect only to a trusted private LAN or VPN."),QString::fromUtf8("Выберите профиль OpenMW. Подключайтесь только через доверенную локальную сеть или VPN.")},
            {QString::fromUtf8("Current OpenMW content profile: %1"),QString::fromUtf8("Текущий профиль OpenMW: %1")},
            {QString::fromUtf8("Multiplayer Mod Manager"),QString::fromUtf8("Менеджер модов кооператива")},
            {QString::fromUtf8("Edit mods / profiles in Data Files"),QString::fromUtf8("Изменить моды / профили в файлах данных")},
            {QString::fromUtf8("Player name"),QString::fromUtf8("Имя игрока")},
            {QString::fromUtf8("Server IPv4"),QString::fromUtf8("IPv4 сервера")},
            {QString::fromUtf8("UDP port"),QString::fromUtf8("UDP-порт")},
            {QString::fromUtf8("Optional private registry IPv4"),QString::fromUtf8("Необязательный IPv4 приватного реестра")},
            {QString::fromUtf8("Registry IPv4"),QString::fromUtf8("IPv4 реестра")},
            {QString::fromUtf8("Registry port"),QString::fromUtf8("Порт реестра")},
            {QString::fromUtf8("Host a private server"),QString::fromUtf8("Создание приватного сервера")},
            {QString::fromUtf8("Advertise this host on the trusted private network"),QString::fromUtf8("Показывать сервер в доверенной приватной сети")},
            {QString::fromUtf8("Legacy / automatic world"),QString::fromUtf8("Старый / автоматический мир")},
            {QString::fromUtf8("New world"),QString::fromUtf8("Новый мир")},
            {QString::fromUtf8("Save profile settings"),QString::fromUtf8("Сохранить настройки профиля")},
            {QString::fromUtf8("Back up world"),QString::fromUtf8("Создать резервную копию")},
            {QString::fromUtf8("Restore backup"),QString::fromUtf8("Восстановить копию")},
            {QString::fromUtf8("Server profile"),QString::fromUtf8("Профиль сервера")},
            {QString::fromUtf8("Server name"),QString::fromUtf8("Название сервера")},
            {QString::fromUtf8("Host adapter IPv4"),QString::fromUtf8("IPv4 сетевого адаптера хоста")},
            {QString::fromUtf8("Host UDP port"),QString::fromUtf8("UDP-порт хоста")},
            {QString::fromUtf8("Maximum players"),QString::fromUtf8("Максимум игроков")},
            {QString::fromUtf8("Start a server on the host PC, then join using its address."),QString::fromUtf8("Запустите сервер на компьютере хоста, затем подключитесь по его адресу.")},
            {QString::fromUtf8("Create / Start Server"),QString::fromUtf8("Создать / запустить сервер")},
            {QString::fromUtf8("Join Game / Direct Connect"),QString::fromUtf8("Подключиться напрямую")},
            {QString::fromUtf8("Browse Servers"),QString::fromUtf8("Список серверов")},
            {QString::fromUtf8("Close"),QString::fromUtf8("Закрыть")},
            {QString::fromUtf8("Stop & Save"),QString::fromUtf8("Остановить и сохранить")},
            {QString::fromUtf8("Restart"),QString::fromUtf8("Перезапустить")},
            {QString::fromUtf8("Join My Server"),QString::fromUtf8("Войти на свой сервер")},
            {QString::fromUtf8("Server log will appear here"),QString::fromUtf8("Здесь появится журнал сервера")},
            {QString::fromUtf8("Export server log"),QString::fromUtf8("Экспорт журнала")},
            {QString::fromUtf8("Export recent server log"),QString::fromUtf8("Экспорт последних записей журнала")},
            {QString::fromUtf8("Text files (*.txt)"),QString::fromUtf8("Текстовые файлы (*.txt)")},
            {QString::fromUtf8("Could not export server log."),QString::fromUtf8("Не удалось экспортировать журнал.")},
            {QString::fromUtf8("Recent server log exported."),QString::fromUtf8("Последние записи журнала экспортированы.")},
            {QString::fromUtf8("Legacy: world selected by content, address and port."),QString::fromUtf8("Старый профиль: мир определяется модами, адресом и портом.")},
            {QString::fromUtf8("World: %1 | Bound OpenMW content profile: %2"),QString::fromUtf8("Мир: %1 | Связанный профиль OpenMW: %2")},
            {QString::fromUtf8("Create independent world"),QString::fromUtf8("Создание отдельного мира")},
            {QString::fromUtf8("Profile name"),QString::fromUtf8("Имя профиля")},
            {QString::fromUtf8("Independent world created. Start Server to initialize its save."),QString::fromUtf8("Отдельный мир создан. Запустите сервер, чтобы создать сохранение.")},
            {QString::fromUtf8("Save server profile"),QString::fromUtf8("Сохранение профиля сервера")},
            {QString::fromUtf8("Profile settings saved."),QString::fromUtf8("Настройки профиля сохранены.")},
            {QString::fromUtf8("Verified backup created: %1"),QString::fromUtf8("Проверенная резервная копия создана: %1")},
            {QString::fromUtf8("Backup failed"),QString::fromUtf8("Ошибка резервного копирования")},
            {QString::fromUtf8("No backups for this world."),QString::fromUtf8("Для этого мира нет резервных копий.")},
            {QString::fromUtf8("Restore this world"),QString::fromUtf8("Восстановление мира")},
            {QString::fromUtf8("Select a backup"),QString::fromUtf8("Выберите копию")},
            {QString::fromUtf8("Confirm restore"),QString::fromUtf8("Подтвердите восстановление")},
            {QString::fromUtf8("Replace the selected world's current state with this backup? Existing generations will be archived first."),QString::fromUtf8("Заменить текущее состояние мира этой копией? Существующие поколения сохранений будут сначала архивированы.")},
            {QString::fromUtf8("World restored. Pre-restore archive: %1"),QString::fromUtf8("Мир восстановлен. Архив перед восстановлением: %1")},
            {QString::fromUtf8("Restore failed"),QString::fromUtf8("Ошибка восстановления")},
            {QString::fromUtf8("Enter a numeric IPv4 address and a valid ASCII player name (1-32 bytes)."),QString::fromUtf8("Введите IPv4 и имя игрока латиницей (1–32 байта ASCII).")},
            {QString::fromUtf8("Invalid private registry IPv4."),QString::fromUtf8("Некорректный IPv4 приватного реестра.")},
            {QString::fromUtf8("Enter your adapter IPv4 and a valid ASCII server name (1-100 bytes)."),QString::fromUtf8("Введите IPv4 своего адаптера и название сервера латиницей (1–100 байт ASCII).")},
            {QString::fromUtf8("Discovery needs a game port below 65535."),QString::fromUtf8("Для обнаружения нужен игровой порт меньше 65535.")},
            {QString::fromUtf8("Start private server"),QString::fromUtf8("Запуск приватного сервера")},
            {QString::fromUtf8("Start one server for this content profile? Use only your own adapter address and a trusted private network. Do not start a second server on the same save."),QString::fromUtf8("Запустить сервер с этим профилем модов? Используйте адрес своего адаптера и доверенную приватную сеть. Не запускайте второй сервер с тем же сохранением.")},
            {QString::fromUtf8("Starting managed server. Join My Server becomes available after native readiness."),QString::fromUtf8("Сервер запускается. Вход на свой сервер станет доступен после его готовности.")},
            {QString::fromUtf8("Your server is not ready yet."),QString::fromUtf8("Ваш сервер ещё не готов.")},
            {QString::fromUtf8("Server build or ordered mod requirements do not match. Open Mod Manager for details."),QString::fromUtf8("Сборка или порядок модов не совпадают с сервером. Откройте менеджер модов для подробностей.")},
            {QString::fromUtf8("Content compatibility unverified"),QString::fromUtf8("Совместимость модов не проверена")},
            {QString::fromUtf8("A complete enforced mod check is unavailable. Continue using the game's own connection checks?"),QString::fromUtf8("Полная проверка обязательных модов недоступна. Продолжить со встроенной проверкой игры?")},
            {QString::fromUtf8("Cannot start game client."),QString::fromUtf8("Не удалось запустить игровой клиент.")},
            {QString::fromUtf8("Server: %1 | Players: %2 | Endpoint: %3:%4"),QString::fromUtf8("Сервер: %1 | Игроки: %2 | Адрес: %3:%4")},
            {QString::fromUtf8("Morrowind Together - Server Browser (private test)"),QString::fromUtf8("Morrowind Together — Список приватных серверов")},
            {QString::fromUtf8("Refresh searches the selected endpoint, local network and optional private registry."),QString::fromUtf8("Обновление ищет серверы по выбранному адресу, в локальной сети и приватном реестре.")},
            {QString::fromUtf8("Filter by server name or address"),QString::fromUtf8("Поиск по названию или адресу")},
            {QString::fromUtf8("Server"),QString::fromUtf8("Сервер")},
            {QString::fromUtf8("Address"),QString::fromUtf8("Адрес")},
            {QString::fromUtf8("Players"),QString::fromUtf8("Игроки")},
            {QString::fromUtf8("Ping (ms)"),QString::fromUtf8("Пинг (мс)")},
            {QString::fromUtf8("Version"),QString::fromUtf8("Версия")},
            {QString::fromUtf8("Protocol"),QString::fromUtf8("Протокол")},
            {QString::fromUtf8("Compatibility"),QString::fromUtf8("Совместимость")},
            {QString::fromUtf8("Refresh"),QString::fromUtf8("Обновить")},
            {QString::fromUtf8("Select server"),QString::fromUtf8("Выбрать сервер")},
            {QString::fromUtf8("Inspect server mods"),QString::fromUtf8("Проверить моды сервера")},
            {QString::fromUtf8("Different build"),QString::fromUtf8("Другая сборка")},
            {QString::fromUtf8("Content mismatch / unknown"),QString::fromUtf8("Моды не совпадают / неизвестны")},
            {QString::fromUtf8("Password unsupported"),QString::fromUtf8("Пароль не поддерживается")},
            {QString::fromUtf8("Compatible"),QString::fromUtf8("Совместимо")},
            {QString::fromUtf8("%1 responding server(s). %2"),QString::fromUtf8("Ответило серверов: %1. %2")},
            {QString::fromUtf8("Private registry did not respond; direct connect remains available."),QString::fromUtf8("Приватный реестр не ответил; прямое подключение доступно.")},
            {QString::fromUtf8("Only directly responding endpoints are shown."),QString::fromUtf8("Показаны только ответившие серверы.")},
            {QString::fromUtf8("Searching for private servers..."),QString::fromUtf8("Поиск приватных серверов…")},
            {QString::fromUtf8("Missing / not enabled"),QString::fromUtf8("Отсутствует / не включён")},
            {QString::fromUtf8("Wrong load order"),QString::fromUtf8("Неверный порядок загрузки")},
            {QString::fromUtf8("CRC32 mismatch"),QString::fromUtf8("CRC32 не совпадает")},
            {QString::fromUtf8("Checksum not required"),QString::fromUtf8("Контрольная сумма не требуется")},
            {QString::fromUtf8("Match"),QString::fromUtf8("Совпадает")},
            {QString::fromUtf8("Extra enabled file"),QString::fromUtf8("Лишний активный файл")},
            {QString::fromUtf8("Any"),QString::fromUtf8("Любая")},
            {QString::fromUtf8("No discovery endpoint for this address or port."),QString::fromUtf8("Для этого адреса или порта обнаружение недоступно.")},
            {QString::fromUtf8("Checking server mods"),QString::fromUtf8("Проверка модов сервера")},
            {QString::fromUtf8("Requesting server content requirements..."),QString::fromUtf8("Запрос списка обязательных модов…")},
            {QString::fromUtf8("Cancel"),QString::fromUtf8("Отмена")},
            {QString::fromUtf8("Server did not return a complete mod list. Discovery may be disabled or unreachable."),QString::fromUtf8("Сервер не вернул полный список модов. Обнаружение может быть отключено или недоступно.")},
            {QString::fromUtf8("Server requirements changed during retrieval."),QString::fromUtf8("Требования сервера изменились во время запроса.")},
            {QString::fromUtf8("Server changed a content requirement during retrieval."),QString::fromUtf8("Сервер изменил требование к моду во время запроса.")},
            {QString::fromUtf8("Received %1 / %2 requirements"),QString::fromUtf8("Получено требований: %1 / %2")},
            {QString::fromUtf8("Server returned duplicate filenames."),QString::fromUtf8("Сервер вернул повторяющиеся имена файлов.")},
            {QString::fromUtf8("Check cancelled."),QString::fromUtf8("Проверка отменена.")},
            {QString::fromUtf8("Morrowind Together - Multiplayer Mod Manager"),QString::fromUtf8("Morrowind Together — Менеджер модов")},
            {QString::fromUtf8("OpenMW profile: %1 | %2 enabled files. Edit and clone profiles in Data Files."),QString::fromUtf8("Профиль OpenMW: %1 | Активных файлов: %2. Изменяйте и копируйте профили в файлах данных.")},
            {QString::fromUtf8("Local manifest. Compare with a live server or import a host manifest."),QString::fromUtf8("Локальный манифест. Сравните с сервером или импортируйте манифест хоста.")},
            {QString::fromUtf8("Content file"),QString::fromUtf8("Файл модификации")},
            {QString::fromUtf8("Local order"),QString::fromUtf8("Локальный порядок")},
            {QString::fromUtf8("Server order"),QString::fromUtf8("Порядок сервера")},
            {QString::fromUtf8("Local CRC32"),QString::fromUtf8("Локальный CRC32")},
            {QString::fromUtf8("Server CRC32"),QString::fromUtf8("CRC32 сервера")},
            {QString::fromUtf8("Status"),QString::fromUtf8("Статус")},
            {QString::fromUtf8("Enabled"),QString::fromUtf8("Включён")},
            {QString::fromUtf8("Ordered requirements match."),QString::fromUtf8("Требования и порядок файлов совпадают.")},
            {QString::fromUtf8("Content mismatch. Correct the Data Files profile before joining."),QString::fromUtf8("Моды не совпадают. Исправьте профиль в файлах данных перед входом.")},
            {QString::fromUtf8("Check live server"),QString::fromUtf8("Проверить сервер")},
            {QString::fromUtf8("Import host manifest"),QString::fromUtf8("Импорт манифеста хоста")},
            {QString::fromUtf8("Export local manifest"),QString::fromUtf8("Экспорт локального манифеста")},
            {QString::fromUtf8("Live server:"),QString::fromUtf8("Сервер:")},
            {QString::fromUtf8("Live server uses a different build."),QString::fromUtf8("Сервер использует другую сборку.")},
            {QString::fromUtf8("Server does not enforce content."),QString::fromUtf8("Сервер не требует совпадения модов.")},
            {QString::fromUtf8("Open host manifest"),QString::fromUtf8("Открыть манифест хоста")},
            {QString::fromUtf8("JSON manifests (*.json)"),QString::fromUtf8("Манифесты JSON (*.json)")},
            {QString::fromUtf8("Imported manifest (not a live server check):"),QString::fromUtf8("Импортированный манифест (без проверки сервера):")},
            {QString::fromUtf8("Export enabled content"),QString::fromUtf8("Экспорт активных файлов")},
            {QString::fromUtf8("Manifest export failed."),QString::fromUtf8("Ошибка экспорта манифеста.")},
            {QString::fromUtf8("Exported names and CRC32 only; no game data copied."),QString::fromUtf8("Экспортированы только имена и CRC32, без игровых файлов.")},
            {QString::fromUtf8("Verifying world storage and completing disk operation..."),QString::fromUtf8("Проверка сохранения и выполнение операции с диском…")},
            {QString::fromUtf8("World save management"),QString::fromUtf8("Управление сохранениями")},
            {QString::fromUtf8("Stopped"),QString::fromUtf8("Остановлен")},
            {QString::fromUtf8("Running"),QString::fromUtf8("Запущен")},
            {QString::fromUtf8("World save failed"),QString::fromUtf8("Ошибка сохранения мира")},
            {QString::fromUtf8("Starting"),QString::fromUtf8("Запуск")},
            {QString::fromUtf8("--- Starting dedicated server ---"),QString::fromUtf8("--- Запуск выделенного сервера ---")},
            {QString::fromUtf8("Failed to start"),QString::fromUtf8("Ошибка запуска")},
            {QString::fromUtf8("Stopped — world saved"),QString::fromUtf8("Остановлен — мир сохранён")},
            {QString::fromUtf8("Exited — clean save not confirmed"),QString::fromUtf8("Завершён — сохранение не подтверждено")},
            {QString::fromUtf8("Server exited with code %1"),QString::fromUtf8("Сервер завершился с кодом %1")},
            {QString::fromUtf8("Waiting for save and shutdown; process not forcibly terminated"),QString::fromUtf8("Ожидание сохранения и завершения без принудительной остановки")},
            {QString::fromUtf8("Still starting — check logs"),QString::fromUtf8("Запуск продолжается — проверьте журнал")},
            {QString::fromUtf8("Saving before restart"),QString::fromUtf8("Сохранение перед перезапуском")},
            {QString::fromUtf8("Saving before shutdown"),QString::fromUtf8("Сохранение перед остановкой")},
            {QString::fromUtf8("Multiplayer"),QString::fromUtf8("Кооператив")},
            {QString::fromUtf8("No game selected"),QString::fromUtf8("Игра не выбрана")},
            {QString::fromUtf8("Select your game files on the Data Files page first."),QString::fromUtf8("Сначала выберите файлы игры на странице файлов данных.")},
            {QString::fromUtf8("Content profile mismatch"),QString::fromUtf8("Несовпадение профиля модов")},
            {QString::fromUtf8("Some configured files are missing or differ from the selected load order. Check Data Files before hosting or joining."),QString::fromUtf8("Некоторые файлы отсутствуют или отличаются по порядку загрузки. Проверьте файлы данных перед запуском.")},
            {QString::fromUtf8("Play offline"),QString::fromUtf8("Играть без сети")},
            {QString::fromUtf8("Server running"),QString::fromUtf8("Сервер запущен")},
            {QString::fromUtf8("Save and stop the managed server? Close the launcher again after the server stops."),QString::fromUtf8("Сохранить и остановить сервер? Закройте лаунчер ещё раз после остановки.")},
            {QString::fromUtf8("Stop the managed server before launching offline or closing the launcher."),QString::fromUtf8("Остановите сервер перед одиночной игрой или закрытием лаунчера.")},
            {QString::fromUtf8("Cannot start the packaged game client."),QString::fromUtf8("Не удалось запустить игровой клиент.")},
            {QString::fromUtf8("Join"),QString::fromUtf8("Подключение")},
            {QString::fromUtf8("Host"),QString::fromUtf8("Создание сервера")},
            {QString::fromUtf8("Mods"),QString::fromUtf8("Моды")},
            {QString::fromUtf8("Saves"),QString::fromUtf8("Сохранения")},
            {QString::fromUtf8("Logs"),QString::fromUtf8("Журнал")},
            {QString::fromUtf8("Network"),QString::fromUtf8("Сеть")},
            {QString::fromUtf8("Language"),QString::fromUtf8("Язык")},
            {QString::fromUtf8("Language saved. Reopen Multiplayer to apply; restart the launcher to update its toolbar."),QString::fromUtf8("Язык сохранён. Откройте кооператив заново; перезапустите лаунчер для обновления панели.")},
            {QString::fromUtf8("Choose a server or enter your friend's IPv4. Both players need the same build and content."),QString::fromUtf8("Выберите сервер или введите IPv4 друга. Игрокам нужны одинаковые сборка и моды.")},
            {QString::fromUtf8("Your world, your rules"),QString::fromUtf8("Ваш мир, ваши правила")},
            {QString::fromUtf8("Select a named world or create a new one. The local OpenMW content profile is used for hosting."),QString::fromUtf8("Выберите именованный мир или создайте новый. Для сервера используется текущий профиль OpenMW.")},
            {QString::fromUtf8("Manage active mods and compare required files before joining."),QString::fromUtf8("Управляйте активными модами и сравнивайте обязательные файлы до подключения.")},
            {QString::fromUtf8("Stop the server before creating or restoring a backup."),QString::fromUtf8("Остановите сервер перед созданием или восстановлением копии.")},
            {QString::fromUtf8("Selected world: %1"),QString::fromUtf8("Выбранный мир: %1")},
            {QString::fromUtf8("Backup list"),QString::fromUtf8("Список копий")},
            {QString::fromUtf8("No verified snapshot files found."),QString::fromUtf8("Файлы резервных копий не найдены.")},
            {QString::fromUtf8("Refresh backups"),QString::fromUtf8("Обновить копии")},
            {QString::fromUtf8("Private discovery settings"),QString::fromUtf8("Настройки приватного обнаружения")},
            {QString::fromUtf8("Only compatible"),QString::fromUtf8("Только совместимые")},
            {QString::fromUtf8("Hide full servers"),QString::fromUtf8("Скрыть заполненные")},
            {QString::fromUtf8("Copy address"),QString::fromUtf8("Копировать адрес")},
            {QString::fromUtf8("No server selected"),QString::fromUtf8("Сервер не выбран")},
            {QString::fromUtf8("Selected: %1 | %2"),QString::fromUtf8("Выбран: %1 | %2")},
            {QString::fromUtf8("Local server"),QString::fromUtf8("Локальный сервер")},
            {QString::fromUtf8("Use this PC"),QString::fromUtf8("Этот компьютер")},
            {QString::fromUtf8("Start by choosing Join or Host."),QString::fromUtf8("Начните с подключения или создания сервера.")},
            {QString::fromUtf8("World backups do not include client character saves."),QString::fromUtf8("Копии мира не включают клиентские сохранения персонажей.")},
            {QString::fromUtf8("Return to Data Files"),QString::fromUtf8("Вернуться к файлам данных")},
            {QString::fromUtf8("Latest server output"),QString::fromUtf8("Последние записи сервера")},
            {QString::fromUtf8("Copy connection address"),QString::fromUtf8("Копировать адрес подключения")},
            {QString::fromUtf8("Address copied."),QString::fromUtf8("Адрес скопирован.")},
            {QString::fromUtf8("Choose language"),QString::fromUtf8("Выберите язык")},
            {QString::fromUtf8("Server management"),QString::fromUtf8("Управление сервером")},
            {QString::fromUtf8("Content files"),QString::fromUtf8("Файлы модов")},
            {QString::fromUtf8("Save management"),QString::fromUtf8("Управление сохранениями")},
            {QString::fromUtf8("Private network only"),QString::fromUtf8("Только приватная сеть")},
            {QString::fromUtf8("Select or create a world on the Host tab."),QString::fromUtf8("Выберите или создайте мир на вкладке сервера.")},
            {QString::fromUtf8("Launch failed"),QString::fromUtf8("Ошибка запуска")},
            {QString::fromUtf8("Choose local adapter"),QString::fromUtf8("Выбрать локальный адаптер")},
            {QString::fromUtf8("No snapshot files found."),QString::fromUtf8("Файлы резервных копий не найдены.")}
        };
        const auto key=QString::fromUtf8(source);
        return dictionary.value(key,key);
    }
    // Scoped to the multiplayer windows, leaving upstream OpenMW themes untouched.
    inline void applyMorrowindStyle(QWidget& window)
    {
        window.setStyleSheet(QString::fromLatin1(R"QSS(
            QDialog { background: #191813; color: #e6d9bb; }
            QWidget { color: #e6d9bb; font-size: 13px; }
            QLabel#mtTitle { color: #dfba73; font-family: Georgia, serif; font-size: 29px; font-weight: bold; }
            QLabel#mtEyebrow { color: #ac9a71; font-size: 11px; font-weight: bold; }
            QLabel#mtMuted { color: #b7ad95; }
            QLabel#mtStatus { background: #28251d; border: 1px solid #5b4c32; border-radius: 4px; padding: 9px; }
            QGroupBox { background: #211f19; border: 1px solid #5f5137; border-radius: 5px; margin-top: 15px; padding: 10px; }
            QGroupBox::title { subcontrol-origin: margin; left: 12px; color: #e1bb74; padding: 0 6px; font-weight: bold; }
            QTabWidget::pane { border: 1px solid #635337; background: #211f19; border-radius: 4px; }
            QTabBar::tab { background: #27241d; color: #c6b895; border: 1px solid #544733; padding: 10px 15px; margin-right: 2px; }
            QTabBar::tab:selected { background: #3b3222; color: #f4d18c; border-bottom: 2px solid #c09a51; }
            QTabBar::tab:hover { background: #393023; }
            QPushButton { background: #322c21; border: 1px solid #77613c; border-radius: 4px; padding: 7px 12px; color: #ead9b5; }
            QPushButton:hover { background: #493b26; border-color: #ba9653; }
            QPushButton:pressed { background: #251f17; }
            QPushButton#mtPrimary { background: #b28c4c; color: #1b160d; border-color: #d3b479; font-weight: bold; }
            QPushButton#mtPrimary:hover { background: #c9a466; }
            QPushButton:disabled, QPushButton#mtPrimary:disabled { background: #26241f; color: #827a68; border-color: #4a4336; }
            QLineEdit, QSpinBox, QComboBox, QPlainTextEdit, QListWidget, QTableWidget { background: #151510; border: 1px solid #66553b; border-radius: 3px; padding: 5px; color: #eadfca; selection-background-color: #675030; selection-color: #fff3d5; }
            QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: #d0a962; }
            QComboBox QAbstractItemView { background: #29241b; color: #e7d8b8; selection-background-color: #675030; }
            QHeaderView::section { background: #352e21; border: 0; border-right: 1px solid #655336; border-bottom: 1px solid #655336; padding: 7px; color: #e6c68b; }
            QTableWidget { alternate-background-color: #242119; gridline-color: #3e3628; }
            QCheckBox { spacing: 7px; }
            QCheckBox:disabled, QLabel:disabled { color: #8e8573; }
            QPlainTextEdit { font-family: Consolas, monospace; }
            QScrollArea { background: transparent; border: none; }
            QWidget#mtPage { background: #211f19; }
            QToolTip { background: #30291e; color: #f0dfbd; border: 1px solid #a68a53; }
        )QSS"));
    }
}
