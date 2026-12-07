# Физические MIDI-разъёмы X32

На задней панели X32/X32 Rack — два 5-контактных DIN-разъёма MIDI: **MIDI In** и **MIDI Out**. В спецификации они значатся как «MIDI inputs / outputs — 1/1», отдельного **MIDI Thru** нет. [Руководство X32 Rack, стр. 10 (элемент 28)](../docs/manuals/X32_Rack_User_Manual_EN.pdf#page=10) · [стр. 58 (спецификация)](../docs/manuals/X32_Rack_User_Manual_EN.pdf#page=58)

## MIDI In (вход)

Принимает MIDI-сообщения извне (секвенсор, клавиатура, контроллер, другой пульт). Что пульт делает с входящими сообщениями, задаётся на **SETUP → remote**:

- **MIDI In/Out** — включает сам физический MIDI-порт (приём и передачу).
- **Enable MIDI Scene Recall** — разрешает переключение сцен входящими Program Change.
- Управление параметрами (faders, mutes, …) через DAW Remote по протоколу Mackie Control или HUI.

Приём сцен: Program Change 1–100 на MIDI-канале 1 загружает соответствующую сцену внутреннего шоу. Обязательные условия — включены **MIDI In/Out** для нужного подключения (физические разъёмы X32 или S16, либо карта XUF) и **Enable MIDI Scene Recall**; при включённом в **SETUP → global** флажке «Confirm Pop-Ups / Scene Load» загрузка сцены ждёт ручного подтверждения. [§7.7.3, стр. 48](../docs/manuals/X32_Rack_User_Manual_EN.pdf#page=48) · [MIDI Implementation, стр. 60](../docs/manuals/X32_Rack_User_Manual_EN.pdf#page=60)

## MIDI Out (выход)

Отправляет MIDI-сообщения наружу. Что именно передаётся:

- **Событие сцены** — каждой сцене можно назначить одну команду (Off / Program Change / Control Change / Note), она шлётся один раз при загрузке сцены.
- **ASSIGN** — энкодеры 1–4 и кнопки 5–12 секции Assign назначаются на отправку CC/PC/Note; кнопки работают в режиме MIDI Push (моментальный) или MIDI Toggle (фиксация).

[MIDI Implementation, стр. 60–61](../docs/manuals/X32_Rack_User_Manual_EN.pdf#page=60)

## Отличие от других MIDI-интерфейсов

DIN-разъёмы — один из нескольких MIDI-каналов пульта. На **SETUP → remote** энкодер 5 выбирает, какой интерфейс использует remote (MIDI In/Out или MIDI карты X-USB), а энкодер 6 переключает опции: **MIDI In/Out**, **Card MIDI**, **USB In/Out**, **RTP MIDI**, **Enable MIDI Scene Recall**. Карта XUF/X-USB и RTP (Ethernet) — отдельные пути MIDI, не связанные с DIN-разъёмами. Команды секции ASSIGN можно передавать на сцену и обратно по AES50 через MIDI I/O стейджбокса S16.

## Расхождения с моделью проекта

В руководстве (§7.7.3) приём сцен описан как Program Change **1–100** на MIDI CH01 — это нумерация сцен, как она показана на пульте (01–100). Сам байт данных Program Change в MIDI всегда 0-based, и в MIDI Implementation Chart Behringer тот же приём указан как **Prog Change 0–99 → Load Scene 0–99**. Поэтому код и README используют 0-based номер программы (0–99 → слоты 01–100) и совпадают с аппаратным поведением; расхождение с текстом руководства — только в системе отсчёта, а не ошибка.


## Что реально работает в коде
1. Приём сцен (MIDI RX → Scenes) — полностью.

Program Change на CH01 (статус 0xC0) → загрузка сцены 0–99 → слоты 01–100.
Учитываются все предусловия: MIDI In/Out + MIDI Scene Recall (setup.midiOptions биты 0 и 16), MIDI Safe, пустые слоты, Confirm Pop-Ups / Scene Load.
Реализовано под Windows (WinMM, src/app.cpp) и macOS (CoreMIDI, platform/macos, упомянуто в README:344) — берётся первый доступный входной порт.
2. Передача события сцены (MIDI TX → Scenes) — полностью.

Каждой сцене — одна команда (Off / Program Change / Control Change / Note), шлётся один раз при загрузке. Кодирование — src/console/scenes.cpp:5-9, отправка через первый аппаратный MIDI-выход / MIDI Mapper (WinMM) или CoreMIDI.
3. Экран SETUP → remote — есть: чекбоксы MIDI In/Out, Card MIDI, USB In/Out, RTP MIDI, MIDI Scene Recall и селектор порта (MIDI I/O / Card MIDI), всё сохраняется в настройках и отдаётся по OSC (/-prefs/remote/ioenable).

Покрыто тестами tests/panel.cpp:337-353.

Что НЕ реализовано (есть только как опция/план)
Что	Статус
Card MIDI, USB In/Out, RTP MIDI	Чекбоксы на экране есть и сохраняются, но не подключены к реальным портам — приём/передача всегда идёт через первый WinMM/CoreMIDI. Работают только биты 0 и 16.
ASSIGN секция	Не реализована — и это правильно: X32 Rack физически не имеет секции ASSIGN: «the only product in the X32 family that does not feature any ASSIGN section controls»). В плане она описана только для старших моделей X32.
DAW Remote (Mackie Control / HUI)	Поле protocol (Mackie Ctrl/HUI) есть в модели и на экране, но обработка faders/mutes по этому протоколу не реализована.

## Полная реализация MIDI — план работ

Декомпозиция того, что осталось, чтобы все MIDI-пути пульта (DIN, Card MIDI, USB In/Out, RTP) и DAW Remote заработали целиком. Сейчас реально работает только «первый системный порт» (см. выше «Что реально работает»). Пункты идут по зависимостям, не по важности.

### 1. Единый MIDI-слой (общий код + платформенные адаптеры)
Логика сейчас продублирована: WinMM в `src/app.cpp` (`sceneMidi`, `MM_MIM_DATA`) и CoreMIDI в `src/platform/macos/app.mm` (`midi`, `receiveMidi`). Для остальных путей дублирование будет только расти. Нужен общий слой, как у аудиотракта (README: общий DSP/транспорт, платформенные — только адаптеры ОС):
- интерфейс `MidiIn`/`MidiOut`: open/close/start/stop/send и колбэк сырых байт;
- общий парсер: running status, sysex (F0…F7) с буферизацией, system common/realtime — сейчас принимаются только короткие сообщения ≤3 байт (WinMM шлёт только `MM_MIM_DATA`, macOS буферизует максимум 3 байта);
- общий формирователь: PC/CC/Note (уже есть в `src/console/scenes.cpp`), отправка sysex.

### 2. Перечисление и выбор устройств (вместо device 0)
Сейчас всегда берётся первый порт: WinMM `midiInOpen(...,0,...)` / `midiOutGetNumDevs()+первый MOD_MIDIPORT`, CoreMIDI `MIDIGetSource(0)` / `MIDIGetDestination(0)`. Нужно:
- перечисление входов/выходов с именами (`midiInGetDevCaps`/`midiOutGetDevCaps`, `kMIDIPropertyDisplayName`);
- сохранение выбранного устройства в настройках (по имени/идентификатору);
- маппинг `setup.midiPort` (0=MIDI I/O, 1=Card MIDI) и битов `setup.midiOptions` (0=MIDI In/Out, 1=Card MIDI, 2=USB In/Out, 3=RTP MIDI, 4=Scene Recall) на конкретный endpoint.

### 3. Card MIDI / USB In/Out
- Реальный пульт: X-USB/XUF экспонирует USB-MIDI как class-compliant устройство (отдельно от DIN-разъёмов).
- В проекте виртуальная X-USB — аудио-only (`src/platform/macos/xusb_driver.cpp`, `src/audio/xusb_registration.h`), MIDI-интерфейс не экспонирует. Варианты эмуляции USB-MIDI:
  - выбор реального class-compliant USB MIDI-устройства (X32/X-Touch и т.п.) из списка — проще;
  - собственный виртуальный MIDI-порт (Windows: loopback-драйвер, macOS: CoreMIDI virtual endpoint) — отдельная задача.

### 4. RTP MIDI (Ethernet)
- Реализация RTP-MIDI/AppleMIDI (RFC 6295): UDP-транспорт, сессии (INVITE/OK/BYE), журнал (CK), восстановление, timestamp.
- Существенный объём, независим от пунктов 1–3.

### 5. DAW Remote (Mackie Control / HUI)
- Поле `protocol` (Mackie Ctrl/HUI) и его вывод есть, обработка faders/mutes не реализована.
- Нужен парсер/эмиттер протоколов LC и HUI (pitch bend, note on/off, V-Pot, fader touch, vumeter), привязка к выбранному интерфейсу (`setup.midiPort`).
- Зависит от пунктов 1–2.

### 6. Управление эмулятором через X32-Edit с MIDI-контроллера
- Проверить совместимость существующего OSC-сервера с X32-Edit 4.4.1. В редакторе включить **Mackie Control (Edit)**, выбрать MIDI-вход и выход контроллера и подключить редактор к эмулятору по сети. MIDI-порты в этом сценарии открывает X32-Edit. [Настройка BCF2000 в X32-Edit на примере Behringer](https://www.youtube.com/watch?v=FwSdhQu3ya4)
- На Windows и macOS проверить фейдер, панораму и mute одного канала в обе стороны. Действие на контроллере должно изменить тот же параметр в эмуляторе. При изменении с панели эмулятора сверить положение моторфейдера, индикацию панорамы и кнопку mute с поведением той же связки на физическом X32 Rack.

### 7. Не-цели (зафиксировать явно)
- Отдельный аппаратный разъём MIDI Thru у X32 отсутствует. Прозрачная пересылка произвольных MIDI-сообщений через X32-Edit на DIN-выход пульта в документации редактора не подтверждена.
- ASSIGN-секция: физически отсутствует на X32 Rack — вне scope.

