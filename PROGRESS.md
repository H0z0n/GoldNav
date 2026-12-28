# GoldNav — журнал разработки
База main = origin/main = v1.3.0-dev. Ветка release/1.4. AGENTS.md не найден.
Критерии каждого выпуска: совместимый C++/AMXX/Pawn API, примеры, документация RU/EN, полные тесты Windows x86 и legacy Linux i386, проверка ABI, Pawn и изолированный HLDS, dist и два проверенных ZIP, merge main, push, один prerelease с проверкой SHA и тега. Видео только окна тестового клиента при возможности.
## План
- [x] 4.1 Зоны риска, запрет, срок действия, изменение в движении
- [x] 4.2 Двери, платформы и разрушаемые препятствия
- [x] 4.3 Автоприседание и корпус
- [x] 4.4 Ускорение, торможение и поворот
- [x] 5.1 Патруль
- [x] 5.2 Отступление
- [x] 6.1 Укрытия
- [x] 6.2 Строй
- [x] 7.1 Кэш путей
- [x] 7.2 Дисковый кэш карты
- [x] 7.3 Бюджет и приоритеты
- [x] 7.4 Сравнительный HLDS стресс-тест 100/200
- [x] 8.1 Административный редактор и демонстрация
## Ход работы
Все пять выпусков ожидают проверки и публикации. git ls-remote origin подтвердил базу. Подмодули доступны, найдены LLVM-MinGW, Ninja, Pawn, HLDS и WSL Ubuntu с Docker goldnav-build (wsl -u root). Далее базовая сборка cmake --preset windows-llvm-mingw-i686 и интеграция зон в планировщик.
 + изменения src/navmesh, core, amxx, include, pawn/include и tests/test_path_planner.cpp. Добавлены сферы риска, A*, сглаживание, проверка шага и API. Запускаю cmake --build --preset windows-llvm-mingw-i686, затем ctest --test-dir build/windows-llvm-mingw-i686.
4.1 Windows Release DLL и 10/10 CTest успешно, включая обход, запрет без обхода, замену, истечение, удаление. API в docs/public_api.md. Проверка в движении на HLDS и Linux впереди. Далее 4.2 локальная инвалидация и ожидание.
4.2 src/metamod/obstacle_tracker.*, navmesh/dirty_box.h, core/goldnav_module.*, tests/test_dynamic.cpp. Отслеживание углов BSP, локальная проверка сегментов и ожидание. Повторяю Windows build и CTest.
После исправления неполной правки трекера Windows 10/10, включая test_dynamic. Документированы ограничения остановившихся платформ. Нужны проверки на HLDS. Далее 4.3.
4.API и проверка корпуса в core, amxx, include и pawn/include. При отмене под потолком повторять проверку стоя. Сборка Windows и тесты.
Windows 10/10, включая Test_Posture и низкий потолок. docs/public_api.md описывает ограничение размера 32x32x72. Поведение движка проверить в HLDS. Далее 4.4.
4.4 src/pathfollower, core, amxx, include, pawn и test_dynamic. Сборка и CTest Windows с физическими пределами.
Windows 10/10, Test_PhysicalSpeed разгон, смена цели, разворот и торможение. Далее версия модулей 1.4.0-dev и Linux Release по docs/build_linux.md через wsl -u root docker run --rm goldnav-build, лог build/linux.log.
 + версия 1.4 и pawn/examples/goldnav_lab.sma. Linux legacy 10/10. В build/hlds14 изолированная копия 1. Чистый, только Metamod, AMXX, fakemeta, GoldNav и lab. amxxpc 5/5. Запуск de_dust2 loopback:27914 -nomaster -insecure +sv_lan 1 -condebug. PID build/lab14.pid, завершить только этот процесс.
HLDS Windows 127.0.0.1:27914 de_dust2 AMXX 1.9.0.5294, 30137 узлов 0.7 s, risk=1 speed=200, два replanned, result=3. PID 21804 остановлен. Первый лог build/lab14-first.log. Исправлено отсутствие gamedata в тестовой копии, добавлен временный низкий потолок. Linux file i386, GLIBC до 2.4 AMXX и 2.17 MM, libm libc ld-linux и libdl, nm -D подтвердил новые API и Meta_Attach / AMXX_Attach.
HLDS 14944: swds.dll 0xc0000005 после добавления потолка без модели. Назначена скрытая модель. Чистый повтор PID 6420: crouch=1, crouch=0, blocked=1 speed=200, два replanned, result=3. Остановлен. build/GoldNav-1.4.0-dev-HLDS.log. Видео нет, тест без клиента. Все 5 Pawn примеров собраны после правки. Следом документация и пакеты.
python build/package14.py обновил dist и сверил ZIP CRC и содержимое (13 файлов каждый). Дополнительная проверка изолированной cs_assault через временный build/brushqa.sma, PID build/lab14.pid. Восстановить plugins.ini и gn_lab в тестовой копии перед повтором lab.
### Проверки 1.4.0-dev
- Windows Release cmake --preset windows-llvm-mingw-i686 -DCMAKE_BUILD_TYPE=Release, cmake --build --preset windows-llvm-mingw-i686, ctest --test-dir build/windows-llvm-mingw-i686 10/10. Linux Release goldnav-build 10/10. Pawn 5/5, AMXX 1.9.
- cs_assault, изолированный HLDS, build/brushqa.sma. Угол двери 0/90/0, solid стекла 4/0. Вызов Use и velocity не сдвинули созданную платформу, поэтому тест перемещал func_plat через SetOrigin 166→246. Граф готов на контрольных замерах. Проверка состояния объектов, не поездки. Все тестовые процессы остановлены.
- README.md, README.ru.md, dist. Команда gn_lab, goldnav_set_risk/remove_risk, goldnav_set_auto_crouch, goldnav_crouch_changed, goldnav_set_acceleration. Ограничения в docs/public_api.md. Далее проверить main, fast-forward и публикация v1.4.0-dev, затем 5.1.
1.4 опубликован https://github.com/H0z0n/GoldNav/releases/tag/v1.4.0-dev = main = origin/main. Проверены оба digest GitHub и содержимое архивов против git show. Не публиковать повторно. Ветка release/1.5 от , следующая задача 5.1 патруль.
5.1 src/pathfollower/patrol.h, core, amxx, API C++/Pawn и tests/test_dynamic.cpp. Сборка Windows, проверка режимов и паузы.
5.1 Windows 10/10, режимы once, loop, pingpong и сохранение задержки. API docs/public_api.md. Проверить HLDS в примере 1.5.
5.2 src/navmesh/retreat.h, core, amxx, include, pawn и tests/test_dynamic.cpp. Версия 1.5.0-dev. Проверка Windows.
Windows 10/10. Исправлен порядок событий отступления в AMXX. Повтор Windows, Linux legacy incremental и демо.
Windows 10/10, Pawn 6/6, HLDS PID 17560 остановлен. build/GoldNav-1.5.0-dev-HLDS.log: точки 0/1, пауза, strict retreat 192.3/192. Linux завис 17/31, WSL WSAETIMEDOUT. Только Ubuntu, все wslhost запущены текущей сборкой в 08:41:41–44, wsl.exe только сборка и диагностика. Перезапуск созданной для сборки сессии и повтор -j 1.
Повтор Linux -j 1 успешен, 10/10, build/linux15retry.log. file i386, readelf libc/libm/libdl/ld-linux GLIBC до 2.17, nm -D новые функции, Meta_Attach и AMXX_Attach. README RU/EN, dist, python build/package15.py, 15 файлов в каждом ZIP, CRC и побайтовая сверка. Видео нет, локальный HLDS без клиента. Далее сверка с коммитом и публикация 1.5.
6.1 src/navmesh/tactics.h, core, API, tests/test_dynamic. Сборка и тест Windows.
6.1 CTest Windows 10/10, Test_Cover проверяет низкие/высокие ящики, недоступный путь и удаление. Далее общий HLDS.
Запуск pawn/examples/goldnav_tactics.sma, gn_tactics на de_dust2. PID build/lab16.pid.
После правки Windows 10/10 и Pawn 7/7. Пересобираю Linux -j 1.
1.6 опубликован https://github.com/H0z0n/GoldNav/releases/tag/v1.6.0-dev тег = main, подтверждены оба digest. От этой базы release/1.7. Далее 7.1 сравнение и кэш маршрутов, 7.2 диск, 7.3 бюджет, 7.4 нагрузка.
Сначала фиксирую базовую нагрузку версии 1.6 до изменения DLL. pawn/examples/goldnav_stress.sma и build/bench.ps1, HLDS loopback de_dust2, 20 игровых секунд при sys_ticrate 100, 100/200 SOLID_BBOX. Среднее время модуля и распределение оценены разностью накопленной статистики в FM_StartFrame.
Baseline 1.6 100 NPC: build/bench-16-100.log. Изначально не хватило мест для 200 (162), расширен поиск точек на T spawn после первых 400 проб, первые 100 не изменены. Закрыт PID 22820 и исправлен finally bench.ps1.
Для 200 NPC оценка p50/p95/p99 упёрлась в верхний предел 10 мс. Расширил до 50 мс и повторяю baseline только 200. Первый лог build/bench-16-200-capped.log.
build/bench-16-200.log: 6/200 за 20 с, p50/95/99 модуля 12.18/15.48/23.43 мс, 91.18 MiB. Лимит edicts 1845, старт 93. Базовые процессы закрыты. Следом 7.1.
7.1 route_cache.h, core/config и goldnav_module, admin_commands, test_dynamic. Сборка Windows.
7.1 Windows 10/10, Test_RouteCache. goldnav_route_cache 0..1024, TTL 5 с, goldnav_status. Далее 7.2 дисковый кэш.
7.2 CMakeLists, navmesh/disk_cache.*, test_dynamic. Формат v1, CRC32 и проверка графа, атомарная запись. Проверка Windows.
7.2 сериализация CTest 10/10, подключены cvar goldnav_disk_cache, goldnav_cache_clear/info и обход чтения при goldnav_rebuild. Проверка Windows и двух запусков HLDS.
На реальной de_dust2 одна связь без разрешённых вариантов сохраняла target. Декодер отклонил файл. Нормализую отсутствующие связи перед записью и повторяю проверку.
7.2 Windows 10/10. build/cache17-1.log generation 580.19 ms, build/cache17-2.log loaded 12.50 ms, 30137 узлов. Время слоя без BSP CRC и процесса. Далее 7.3 бюджет и очередь.
7.3 path_budget.h, core, API, admin_commands, test_dynamic. Приоритет pending с учётом времени, мягкий бюджет между поисками. Версия 1.7.0-dev. Windows build.
7.3 Windows 10/10. 7.4 прогоны build/bench.ps1 17 100 и 17 200; сравнить с 16 и проверить cache/queue.
Первые 17-100/200: максимальный кадр меньше, достижение 4/100 и 1/200 ниже базы, проверяю обход через сетку без дорогостоящего ProbeMove через толпу. Для проверки кэша goldnav_findpath получил необязательное число повторов 1..100.
17b среднее GoldNav 2.542/4.824 мс вместо 6.024/11.121. Завершение 4/100 и 2/200. Проверяю боковой выход без давления вперёд при блокировке агентом. build/route-cache17.log 100 одинаковых запросов 3.479 без кэша и 0.518 мс с 99 hits.
1.7 вариант 17c принят. 48/100 и 6/200, CPU оценка 1.890/4.371 ms. Изолированные HLDS завершены. Повтор Windows 10/10. Запуск Linux Release Docker -j 1, build/linux17.log.
Linux 10/10, проверены i386 GLIBC до 2.17, libm libc ld-linux libdl, nm -D. Windows 10/10 Pawn 8/8. Методика и результаты build/GoldNav-1.7.0-dev-stress.md. FPS 91.30→92.65 при 100 NPC и 70.36→93.11 при 200. Дошли 7→48 и 6→6. Остаются заторы. Видео нет, замеры без клиента. Подготовлена отдельная копия build/client18, совпадение SHA256 de_dust2 BSP подтверждено. Далее публикация 1.7.
1.7 опубликован https://github.com/H0z0n/GoldNav/releases/tag/v1.7.0-dev . Тег и SHA-256 проверены. Ветка release/1.8. Далее 8.1 редактор и демонстрация.
8.1 editor.cpp/h, disk_cache, risk_zones, CMake. Отдельный слой правок, проверка связей, undo и откат, контроль BSP. Проверяю сборку ядра.
Test_MapEdits прошёл, CTest Windows 10/10. Далее подключить overlay к планированию и закрытому интерфейсу администратора.
Подключаю рабочую сетку к маршрутам, серверную goldnav_edit и GoldNav_Editor, приватные лучи и автозагрузку. Версия 1.8.0-dev.
Windows 10/10, Pawn 9/9. gn_edit ADMIN_RCON, один редактор, лучи MSG_ONE_UNRELIABLE. Проверка goldnav_edit и маршрутов на loopback, PID build/lab18.pid.
Локальная QA build/editor18-qa.log: обычный путь 80, с зоной 103, после загрузки 103; unlink/link, отказ дальней связи, delete/add, undo/discard. Далее клиент build/client18, PID build/client18.pid, HLDS build/lab18.pid, временный стенд editorqa только для loopback и вне dist.
Редактор проверен в реальном клиенте на 127.0.0.1:27914. Вторая загрузка HLDS автоматически применила путь 103. До выдачи ADMIN_RCON команда не изменила слой. После выдачи сработали select/block/resize/undo/save/unblock/load. Видео build/GoldNav-1.8.0-dev-editor.mp4 (окно hl.exe PrintWindow только клиентская область 800×600 15 FPS 19 с, 285 кадров проверены). PID 16716 и 23440 остановлены. build/GoldNav-1.8.0-dev-HLDS.log. Запускаю Linux Docker -j 1 build/linux18.log.

## Итоги 1.8.0-dev

Редактор и команды описаны в [инструкции](docs/editor.md). В goldnav.inc добавлены русские комментарии и параметры всех 37 нативов и 15 форвардов. Сигнатуры сохранены. GoldNav_GetVersion возвращает 10800. Оба набора CTest прошли 10/10, Pawn 9/9. Проверены ELF32 i386, GLIBC до 2.17 и экспорты. Финальный запуск Windows HLDS на de_dust2 загрузил 30137 узлов, пять записей правок и плагин 1.8.0-dev.

В build сохранены два архива GoldNav-1.8.0-dev-{windows,linux}.zip, по 21 файлу. [Предрелиз 1.8](https://github.com/H0z0n/GoldNav/releases/tag/v1.8.0-dev).

Дополнительные локальные записи GoldNav-1.4-demo.mp4, GoldNav-1.5-demo.mp4, GoldNav-1.6-demo.mp4 и GoldNav-1.7-demo.mp4 показывают возможности версий на общей сборке 1.7 с адаптированными сценами на cs_assault. Для первого эпизода сокращено время блокировки после застревания в первом прогоне. Результат повторного прохода — ARRIVED. Сравнительные замеры производительности относятся к отдельным прогонам de_dust2.
