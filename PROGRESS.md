# GoldNav — журнал разработки
База main = origin/main = v1.3.0-dev. Ветка release/1.4. AGENTS.md не найден.
Критерии каждого выпуска: совместимый C++/AMXX/Pawn API, примеры, документация RU/EN, полные тесты Windows x86 и legacy Linux i386, проверка ABI, Pawn и изолированный HLDS, dist и два проверенных ZIP, merge main, push, один prerelease с проверкой SHA и тега. Видео только окна тестового клиента при возможности.
## План
- [ ] 4.1 Зоны риска, запрет, срок действия, изменение в движении (в работе)
- [ ] 4.2 Двери, платформы и разрушаемые препятствия
- [ ] 4.3 Автоприседание и корпус
- [ ] 4.4 Ускорение, торможение и поворот
- [ ] 5.1 Патруль
- [ ] 5.2 Отступление
- [ ] 6.1 Укрытия
- [ ] 6.2 Строй
- [ ] 7.1 Кэш путей
- [ ] 7.2 Дисковый кэш карты
- [ ] 7.3 Бюджет и приоритеты
- [ ] 7.4 Сравнительный HLDS стресс-тест 100/200
- [ ] 8.1 Административный редактор и демонстрация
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
