# ESP32 Photo Frame Mobile App - Technical Specification

## Technology Stack

### Core Framework
- **Flutter SDK**: ^3.10.7
- **Dart SDK**: ^3.10.7
- **Target Platforms**: Android 6.0+, iOS 12.0+

### State Management
- **provider**: ^6.1.2 - Simple, scalable state management
- **ChangeNotifier** - For reactive state updates

### Native Integration

#### FFI (Foreign Function Interface)
- **ffi**: ^2.1.0 - Dart FFI for calling native code
- **photoframe_lib** (Rust) - High-performance image processing library
  - Dithering algorithms implementation
  - Color space conversion
  - Image manipulation

#### Rust Compilation Targets
**Android:**
- `aarch64-linux-android` (ARM64)
- `armv7-linux-androideabi` (ARM32)
- `i686-linux-android` (x86)
- `x86_64-linux-android` (x86_64)

**iOS:**
- `aarch64-apple-ios` (ARM64 devices)
- `x86_64-apple-ios` (Intel simulator) 
- `aarch64-apple-ios-sim` (ARM64 simulator)

### Network & Communication
- **web_socket_channel**: ^2.4.0 - WebSocket client implementation
- **network_info_plus**: ^5.0.0 - WiFi information retrieval

### Deep Linking & Navigation
- **app_links**: ^3.5.0 - Universal/App Links and Custom URL schemes
  - Handles `photoframe://connect` scheme
  - Supports initial app launch links
  - Runtime deep link handling

### Image Processing
- **image_picker**: ^1.1.1 - Gallery and camera access
- **image**: ^4.1.7 - Dart image manipulation
- **exif**: ^3.3.0 - EXIF metadata parsing

### UI Components & Theming
- **cupertino_icons**: ^1.0.8 - iOS-style icons
- **flutter_colorpicker**: ^1.0.3 - Color selection widget
- **dynamic_color**: ^1.7.0 - Material You dynamic theming (Android 12+)

### Device Capabilities
- **mobile_scanner**: ^5.1.0 - QR code scanning
- **permission_handler**: ^11.3.1 - Runtime permissions
- **app_settings**: ^5.1.1 - Open system settings
- **wakelock_plus**: ^1.2.8 - Prevent device sleep during uploads

### Storage & Persistence
- **path_provider**: ^2.1.2 - Platform-specific paths
- **shared_preferences**: ^2.2.2 - Key-value storage
- **share_plus**: ^7.2.1 - Native share sheet

### Utilities
- **logger**: ^2.0.2 - Structured logging
- **logging**: ^1.3.0 - Logging infrastructure
- **ansicolor**: ^2.0.3 - Colored console output
- **intl**: ^0.20.2 - Internationalization
- **crypto**: ^3.0.3 - Cryptographic functions (token generation)

### Shared Libraries
- **photoframe_common** (local) - Shared business logic
  - Common models (BoardConfig, QRCodeData, etc.)
  - WebSocket message types
  - Binary format definitions
  - Enums and constants

### Development Dependencies
- **flutter_lints**: ^6.0.0 - Recommended linting rules
- **build_runner**: ^2.4.14 - Code generation
- **json_serializable**: ^6.9.3 - JSON serialization
- **json_annotation**: ^4.10.0 - Annotation for JSON serialization

## Project Structure

```
lib/
├── main.dart                    # App entry point
├── models/                      # Data models
│   ├── binary_model.dart       # .pfr1 binary structure
│   ├── processing_models.dart  # Processing settings/results
│   └── qr_code_data.dart       # QR data model
├── screens/                     # UI screens
│   ├── new_home_screen.dart
│   ├── qr_scanner_screen.dart
│   ├── configuration_screen.dart
│   ├── image_select_screen.dart
│   ├── image_crop_screen.dart
│   ├── dithering_screen.dart
│   ├── processing_wizard.dart
│   ├── upload_screen.dart
│   └── websocket_upload_screen.dart
├── services/                    # Business logic
│   ├── websocket_service.dart
│   ├── dithering_processor.dart
│   ├── binary_converter.dart
│   ├── deep_link_handler.dart
│   ├── wifi_service.dart
│   ├── qr_code_data_service.dart
│   ├── photoframe_dithering_ffi.dart
│   ├── ws_connection_service.dart
│   └── bin_parser.dart
├── state/                       # State management
│   └── image_processing_state.dart
├── widgets/                     # Reusable widgets
│   └── [custom widgets]
├── platform/                    # Platform-specific code
│   └── [platform channels]
└── utils/                       # Utilities
    └── app_logger.dart
```

## Internationalization (i18n)

The mobile app follows the Flutter official localization workflow using `gen-l10n` and ARB files.

### Setup
- `flutter_localizations` and `intl` are included in dependencies.
- `flutter: generate: true` is enabled in `pubspec.yaml`.
- Localization files live under `lib/l10n/`:
  - `app_en.arb`
  - `app_it.arb`
  - Generated files: `app_localizations.dart`, `app_localizations_en.dart`, `app_localizations_it.dart`

### App Integration
`MaterialApp` wires localization delegates and supported locales:

```dart
return MaterialApp(
  localizationsDelegates: const [
    AppLocalizations.delegate,
    GlobalMaterialLocalizations.delegate,
    GlobalWidgetsLocalizations.delegate,
    GlobalCupertinoLocalizations.delegate,
  ],
  supportedLocales: const [Locale('en'), Locale('it')],
  // ...
);
```

### Usage in UI
All user-visible strings are accessed through `AppLocalizations`:

```dart
final l10n = AppLocalizations.of(context)!;
Text(l10n.uploadSuccessTitle);
```

Placeholders are defined in ARB with the appropriate `@...` metadata and used in code as parameters (e.g. `uploadFailedMessage(error)`).

### Regenerating Localizations
When ARB files change, regenerate with:

```bash
flutter gen-l10n
```

### Checklist: Add a New Localized String
1. Add the key to `lib/l10n/app_en.arb` (and a `@key` description if it has placeholders).
2. Add the corresponding translation to `lib/l10n/app_it.arb` with matching placeholders.
3. Run `flutter gen-l10n`.
4. Replace the hardcoded string in UI with `AppLocalizations.of(context)!.<key>`.
5. If the string needs variables, use the generated method (e.g. `errorMessageWithDetails(error)`).
6. Verify UI in both locales (device language or simulator settings).

## Build Configuration

### Android
```gradle
// android/app/build.gradle
android {
    compileSdkVersion 34
    minSdkVersion 23
    targetSdkVersion 34
    
    defaultConfig {
        applicationId "com.example.photoframe"
        versionCode 1
        versionName "1.0.0"
    }
    
    // Native library integration
    sourceSets {
        main.jniLibs.srcDirs = ['src/main/jniLibs']
    }
}
```

### iOS
```ruby
# ios/Podfile
platform :ios, '12.0'

# Enable modular headers for pods
use_modular_headers!

# Link native Rust library
post_install do |installer|
  installer.pods_project.targets.each do |target|
    target.build_configurations.each do |config|
      config.build_settings['ENABLE_BITCODE'] = 'NO'
    end
  end
end
```

## FFI Architecture

### Rust Library Interface

The app communicates with Rust via C FFI:

```dart
// photoframe_dithering_ffi.dart
class PhotoframeDithering {
  static Uint8List? apply({
    required Uint8List imageBytes,
    required int method,
    required int displayType,
    required double ditherStrength,
    required double saturation,
    required double contrast,
    required double brightness,
  }) {
    // Load native library
    final dylib = DynamicLibrary.open('libphotoframe_lib.so'); // Android
    // final dylib = DynamicLibrary.process(); // iOS
    
    // Lookup FFI function
    final applyDithering = dylib.lookupFunction<...>('apply_dithering');
    
    // Call native function
    final result = applyDithering(...);
    
    return result;
  }
}
```

### Build Scripts

**Android Build:**
```bash
#!/bin/bash
# scripts/build_rust_android.sh

TARGETS=("aarch64-linux-android" "armv7-linux-androideabi" 
         "i686-linux-android" "x86_64-linux-android")

for target in "${TARGETS[@]}"; do
    cargo build --release --target=$target --manifest-path=../../rust/photoframe_lib/Cargo.toml
    
    # Copy to Android jniLibs
    case $target in
        aarch64-linux-android)
            mkdir -p android/app/src/main/jniLibs/arm64-v8a
            cp ../../rust/photoframe_lib/target/$target/release/libphotoframe_lib.so \
               android/app/src/main/jniLibs/arm64-v8a/
            ;;
        armv7-linux-androideabi)
            mkdir -p android/app/src/main/jniLibs/armeabi-v7a
            cp ../../rust/photoframe_lib/target/$target/release/libphotoframe_lib.so \
               android/app/src/main/jniLibs/armeabi-v7a/
            ;;
        # ... other targets
    esac
done
```

**iOS/macOS Build:**
```bash
#!/bin/bash
# scripts/build_rust_macos.sh

cargo build --release --target=aarch64-apple-ios
cargo build --release --target=x86_64-apple-ios
cargo build --release --target=aarch64-apple-ios-sim

# Create universal binary
lipo -create \
    ../../rust/photoframe_lib/target/x86_64-apple-ios/release/libphotoframe_lib.a \
    ../../rust/photoframe_lib/target/aarch64-apple-ios-sim/release/libphotoframe_lib.a \
    -output ios/libphotoframe_lib.a
```

## WebSocket Protocol Implementation

### Connection Lifecycle
```dart
class WsConnectionService {
  WebSocketChannel? _channel;
  bool _isConfigReceived = false;
  BoardConfig? _boardConfig;
  
  Future<BoardConfig> connect({required String host, required int port}) async {
    final uri = Uri.parse('ws://$host:$port');
    _channel = IOWebSocketChannel.connect(uri);
    
    // Wait for TCP connection
    await _channel!.ready.timeout(Duration(seconds: 10));
    
    // Listen to incoming messages
    _channel!.stream.listen(
      _handleMessage,
      onError: _handleError,
      onDone: _handleDisconnect,
    );
    
    // Send handshake
    await _sendHandshake();
    
    // Wait for device_info response
    final config = await _waitForDeviceInfo();
    _boardConfig = config;
    _isConfigReceived = true;
    
    return config;
  }
  
  Future<void> _sendHandshake() async {
    final handshake = {
      'type': 'handshake',
      'clientVersion': '1.0.0',
      'platform': 'flutter'
    };
    _channel!.sink.add(jsonEncode(handshake));
  }
  
  void _handleMessage(dynamic message) {
    if (message is String) {
      final json = jsonDecode(message);
      
      // Handle different message types
      switch (json['type']) {
        case 'board_info':
          // Device configuration received
          break;
        case 'ready':
          // Upload session ready
          break;
        case 'chunk_ack':
          // Chunk acknowledged
          break;
        case 'final_response':
          // Upload complete
          break;
        case 'error':
          // Error message
          break;
      }
    }
  }
}
```

### Image Upload Protocol

The upload process follows a strict protocol with three phases:

#### Phase 1: Upload Initialization
Client sends JSON message to initialize upload session:

```dart
// 1. Send upload init message
final initMessage = {
  'type': 'init',
  'filename': 'image.pfr1',  // Must end with .pfr1
  'token': '12345678',       // Session token (8-char hex)
  'timestamp': 1234567890,   // Unix timestamp
  'orientation': 1,          // 0-3 (landscape, portrait, landscapeReverse, portraitReverse)
};

await _channel!.sink.add(jsonEncode(initMessage));
```

**Server validates:**
- Filename has `.pfr1` extension
- Orientation is 0-3
- No other upload is in progress
- Device is not loading/displaying an image

**Server responds with:**
```json
{
  "type": "ready",
  "session_id": 255
}
```

#### Phase 2: Binary Data Transfer
Client sends PFR1 file data in chunks:

```dart
// 2. Send binary data in 4KB chunks
const chunkSize = 4096;
final fileBytes = await File(pfrFilePath).readAsBytes();

for (int offset = 0; offset < fileBytes.length; offset += chunkSize) {
  final end = min(offset + chunkSize, fileBytes.length);
  final chunk = fileBytes.sublist(offset, end);
  
  // Send binary chunk
  _channel!.sink.add(chunk);
  
  // Wait for chunk acknowledgement
  // Server sends: {"type": "chunk_ack", "received": 4096}
  await _waitForChunkAck();
  
  // Update progress
  final progress = (offset + chunk.length) / fileBytes.length;
  _progressController.add(progress);
}
```

**Server behavior:**
- Writes each chunk to temporary file in LittleFS
- Tracks total bytes received
- Sends `chunk_ack` after each chunk
- Enforces file size limit based on display dimensions
- Monitors upload timeout (60 seconds of inactivity)

#### Phase 3: Upload Completion
Client signals end of upload:

```dart
// 3. Send upload end message
final endMessage = {
  'type': 'end',
};

await _channel!.sink.add(jsonEncode(endMessage));
```

**Server validates:**
- PFR1 file structure (magic bytes, header)
- File size matches expected dimensions
- Image can be decoded

**Server responds with:**
```json
{
  "type": "final_response",
  "success": true,
  "message": "Upload successful",
  "filepath": "/image.pfr1"
}
```

Or on error:
```json
{
  "type": "error",
  "code": 400,
  "message": "Invalid PFR1 structure"
}
```

### Complete Upload Implementation

```dart
class WsConnectionService {
  final _uploadProgressController = StreamController<double>.broadcast();
  Stream<double> get uploadProgress => _uploadProgressController.stream;
  
  Future<void> uploadImage({
    required String pfrFilePath,
    required int orientation,
  }) async {
    if (!isConnected) {
      throw Exception('Not connected to device');
    }
    
    // Validate file exists and has correct extension
    final file = File(pfrFilePath);
    if (!await file.exists()) {
      throw Exception('File not found: $pfrFilePath');
    }
    
    final filename = file.path.split('/').last;
    if (!filename.endsWith('.pfr1')) {
      throw Exception('File must have .pfr1 extension');
    }
    
    // Read file data
    final fileBytes = await file.readAsBytes();
    
    // Generate session token (8-char hex)
    final timestamp = DateTime.now().millisecondsSinceEpoch ~/ 1000;
    final token = timestamp.toRadixString(16).padLeft(8, '0');
    
    // Phase 1: Initialize upload
    final initMessage = {
      'type': 'init',
      'filename': filename,
      'token': token,
      'timestamp': timestamp,
      'orientation': orientation,
    };
    
    _channel!.sink.add(jsonEncode(initMessage));
    
    // Wait for ready response
    await _waitForMessage('ready', timeout: Duration(seconds: 5));
    
    // Phase 2: Send binary data in chunks
    const chunkSize = 4096;
    int totalSent = 0;
    
    for (int offset = 0; offset < fileBytes.length; offset += chunkSize) {
      final end = min(offset + chunkSize, fileBytes.length);
      final chunk = fileBytes.sublist(offset, end);
      
      // Send chunk
      _channel!.sink.add(chunk);
      
      // Wait for acknowledgement
      final ack = await _waitForMessage('chunk_ack', timeout: Duration(seconds: 5));
      totalSent = ack['received'] as int;
      
      // Update progress (0.0 to 1.0)
      final progress = totalSent / fileBytes.length;
      _uploadProgressController.add(progress);
    }
    
    // Phase 3: Complete upload
    final endMessage = {'type': 'end'};
    _channel!.sink.add(jsonEncode(endMessage));
    
    // Wait for final response
    final response = await _waitForMessage('final_response', timeout: Duration(seconds: 10));
    
    if (response['success'] != true) {
      throw Exception(response['message'] ?? 'Upload failed');
    }
    
    logger.info('Upload completed: ${response['filepath']}');
  }
  
  Future<Map<String, dynamic>> _waitForMessage(String type, {required Duration timeout}) async {
    final completer = Completer<Map<String, dynamic>>();
    late StreamSubscription subscription;
    
    subscription = _messageController.stream.listen((message) {
      if (message['type'] == type) {
        if (!completer.isCompleted) {
          completer.complete(message);
        }
        subscription.cancel();
      } else if (message['type'] == 'error') {
        if (!completer.isCompleted) {
          completer.completeError(Exception(message['message'] ?? 'Server error'));
        }
        subscription.cancel();
      }
    });
    
    try {
      return await completer.future.timeout(timeout);
    } catch (e) {
      subscription.cancel();
      rethrow;
    }
  }
}
```

### Error Handling

The server can return errors at any stage:

**Error Response Format:**
```json
{
  "type": "error",
  "code": 400,
  "message": "Error description"
}
```

**Common Error Codes:**
- `400`: Bad request (invalid JSON, missing fields, invalid filename)
- `409`: Conflict (upload already in progress, image being loaded)
- `408`: Timeout (no chunk received within 60 seconds)
- `413`: Payload too large (file exceeds display size limit)
- `500`: Internal server error (file write failed, validation failed)

**Timeout Scenarios:**
1. **Connection timeout**: 10 seconds to establish WebSocket
2. **Handshake timeout**: 10 seconds to receive `board_info`
3. **Ready timeout**: 5 seconds to receive `ready` after init
4. **Chunk ACK timeout**: 5 seconds to receive `chunk_ack`
5. **Upload timeout**: 60 seconds of inactivity (server-side)
6. **Final response timeout**: 10 seconds to complete validation

### Upload Flow Diagram

```
Client                           Server
  |                                |
  |-- connect (ws://ip:port) ---->|
  |<--- WebSocket established -----|
  |                                |
  |-- {"type": "handshake"} ------>|
  |<-- {"type": "board_info"} -----|
  |                                |
  |-- {"type": "init", ...} ------>|
  |                                | (validates, creates temp file)
  |<-- {"type": "ready"} ----------|
  |                                |
  |-- Binary chunk (4KB) --------->|
  |                                | (writes to file)
  |<-- {"type": "chunk_ack"} ------|
  |                                |
  |-- Binary chunk (4KB) --------->|
  |<-- {"type": "chunk_ack"} ------|
  |                                |
  |    ... (repeat for all chunks) |
  |                                |
  |-- {"type": "end"} ------------->|
  |                                | (validates PFR1, renames file)
  |<-- {"type": "final_response"} -|
  |                                |
  |-- disconnect ------------------>|
```

### Protocol Constants

```dart
// Timeouts
const connectionTimeout = Duration(seconds: 10);
const handshakeTimeout = Duration(seconds: 10);
const readyTimeout = Duration(seconds: 5);
const chunkAckTimeout = Duration(seconds: 5);
const finalResponseTimeout = Duration(seconds: 10);

// Upload configuration
const chunkSize = 4096;  // 4KB chunks
const maxFileSize = 384025;  // For 800x480 6-color display

// Orientation values
const orientationLandscape = 0;
const orientationPortrait = 1;
const orientationLandscapeReverse = 2;
const orientationPortraitReverse = 3;
```

## Binary Format Specification

### PFR1 Format Structure
```
| Offset | Size | Description                     |
| ------ | ---- | ------------------------------- |
| 0x00   | 4    | Magic bytes: "PFR1"             |
| 0x04   | 1    | Version (1)                     |
| 0x05   | 1    | Display type (0=BW, 1=6-color)  |
| 0x06   | 2    | Width (little-endian)           |
| 0x08   | 2    | Height (little-endian)          |
| 0x0A   | 4    | Timestamp (Unix, little-endian) |
| 0x0E   | 1    | Orientation (0-3)               |
| 0x0F   | 1    | Reserved                        |
| 0x10   | N    | Image data (packed pixels)      |
```

### Implementation
```dart
class BinaryConverter {
  static Uint8List toPfr1({
    required Uint8List imageData,
    required int width,
    required int height,
    required DisplayType displayType,
    required int timestamp,
    required int orientation,
  }) {
    final builder = BytesBuilder();
    
    // Header
    builder.add([0x50, 0x46, 0x52, 0x31]); // "PFR1"
    builder.addByte(1); // Version
    builder.addByte(displayType.value);
    builder.add(_uint16LE(width));
    builder.add(_uint16LE(height));
    builder.add(_uint32LE(timestamp));
    builder.addByte(orientation);
    builder.addByte(0); // Reserved
    
    // Image data
    builder.add(imageData);
    
    return builder.toBytes();
  }
  
  static Uint8List _uint16LE(int value) {
    return Uint8List(2)..buffer.asByteData().setUint16(0, value, Endian.little);
  }
  
  static Uint8List _uint32LE(int value) {
    return Uint8List(4)..buffer.asByteData().setUint32(0, value, Endian.little);
  }
}
```

## Logging System

### Logger Configuration
```dart
// utils/app_logger.dart
import 'package:logger/logger.dart';

final logger = Logger(
  printer: PrettyPrinter(
    methodCount: 0,
    errorMethodCount: 5,
    lineLength: 80,
    colors: true,
    printEmojis: true,
    printTime: true,
  ),
  level: Level.debug, // Change to Level.info for production
);

void initLogging() {
  Logger.level = Level.debug;
}
```

### Usage
```dart
logger.fine('Debug message');
logger.info('Info message');
logger.warning('Warning message');
logger.severe('Error message', error, stackTrace);
```

## Performance Considerations

### Image Processing Optimization
- **Isolate Usage**: Heavy processing on background isolates
- **Native Code**: CPU-intensive dithering in Rust
- **Memory Management**: Dispose large buffers promptly
- **Chunk Processing**: Stream large files in chunks

### Network Optimization
- **Chunk Size**: 4KB chunks for upload
- **Progress Tracking**: Update UI efficiently
- **Connection Pooling**: Reuse WebSocket connection
- **Timeout Handling**: Configurable timeouts

### UI Responsiveness
- **Async Operations**: All I/O and processing async
- **Stream Builders**: Reactive UI updates
- **Debouncing**: Limit slider update frequency
- **Image Caching**: Cache thumbnails and previews

## Platform-Specific Implementation

### Android Permissions
```xml
<!-- android/app/src/main/AndroidManifest.xml -->
<uses-permission android:name="android.permission.INTERNET"/>
<uses-permission android:name="android.permission.CAMERA"/>
<uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE"/>
<uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE"/>
<uses-permission android:name="android.permission.ACCESS_WIFI_STATE"/>
<uses-permission android:name="android.permission.WAKE_LOCK"/>
```

### iOS Permissions
```xml
<!-- ios/Runner/Info.plist -->
<key>NSCameraUsageDescription</key>
<string>Used to scan QR codes for device connection</string>
<key>NSPhotoLibraryUsageDescription</key>
<string>Used to select images for upload to photo frame</string>
```

### Deep Link Configuration

**Android:**
```xml
<!-- android/app/src/main/AndroidManifest.xml -->
<intent-filter android:autoVerify="true">
    <action android:name="android.intent.action.VIEW"/>
    <category android:name="android.intent.category.DEFAULT"/>
    <category android:name="android.intent.category.BROWSABLE"/>
    <data android:scheme="photoframe" android:host="connect"/>
</intent-filter>
```

**iOS:**
```xml
<!-- ios/Runner/Info.plist -->
<key>CFBundleURLTypes</key>
<array>
    <dict>
        <key>CFBundleURLSchemes</key>
        <array>
            <string>photoframe</string>
        </array>
        <key>CFBundleURLName</key>
        <string>com.example.photoframe</string>
    </dict>
</array>
```

## Build & Deployment

### Development Build
```bash
# Install dependencies
flutter pub get

# Build Rust libraries
cd scripts
./build_rust_android.sh  # For Android
./build_rust_macos.sh    # For iOS

# Run in debug mode
flutter run
```

### Production Build
```bash
# Android APK
flutter build apk --release

# Android App Bundle
flutter build appbundle --release

# iOS
flutter build ios --release
```

### Code Generation
```bash
# Generate JSON serialization
flutter pub run build_runner build --delete-conflicting-outputs
```

## Testing Infrastructure

### Unit Tests
```dart
// test/services/binary_converter_test.dart
void main() {
  test('Convert image to PFR1 format', () {
    final result = BinaryConverter.toPfr1(
      imageData: testData,
      width: 800,
      height: 480,
      displayType: DisplayType.sixColor,
      timestamp: 1234567890,
      orientation: 1,
    );
    
    expect(result.length, greaterThan(16));
    expect(result.sublist(0, 4), equals([0x50, 0x46, 0x52, 0x31]));
  });
}
```

### Widget Tests
```dart
// test/screens/home_screen_test.dart
void main() {
  testWidgets('Home screen displays connection options', (tester) async {
    await tester.pumpWidget(MaterialApp(home: NewHomeScreen()));
    
    expect(find.text('Scan QR Code'), findsOneWidget);
    expect(find.text('Enter Manually'), findsOneWidget);
  });
}
```

## Debugging

### Flutter DevTools
- Memory profiling
- Performance tracing
- Network inspection
- Widget inspector

### Platform-Specific Debugging
- **Android**: Android Studio / Logcat
- **iOS**: Xcode / Console.app
- **Rust FFI**: Native logging to stdout

### Common Issues
1. **FFI Library not found**: Ensure Rust build completed
2. **WebSocket connection fails**: Check firewall/network
3. **Permission denied**: Request permissions first
4. **Out of memory**: Optimize image sizes

## ESP32 Server Implementation

### WebSocket Server Architecture

The ESP32 device runs a C++ WebSocket server that implements the upload protocol. The server is implemented in `ws_server.cpp` and uses the following message types:

#### Server Message Types

**1. board_info** - Initial device configuration (sent after handshake):
```json
{
  "type": "board_info",
  "board": "ESP32-S3",
  "flash_size": 16777216,
  "display_type": "six-colors",
  "display_width": 800,
  "display_height": 480,
  "display_rotation": 0,
  "server_version": "1.0.0",
  "file_version": 1,
  "binary_file_size": 384025,
  "battery_level": 85,
  "battery_voltage_mv": 4150,
  "ip_address": "192.168.4.1",
  "ip_port": 81,
  "ssid": "PhotoFrame-XXXX"
}
```

**2. ready** - Upload session initialized:
```json
{
  "type": "ready",
  "session_id": 255
}
```

**3. chunk_ack** - Binary chunk received:
```json
{
  "type": "chunk_ack",
  "received": 4096
}
```

**4. final_response** - Upload completed or failed:
```json
{
  "type": "final_response",
  "success": true,
  "message": "Upload successful",
  "filepath": "/image.pfr1"
}
```

Or on failure:
```json
{
  "type": "final_response",
  "success": false,
  "message": "Invalid image file"
}
```

**5. error** - Protocol error:
```json
{
  "type": "error",
  "code": 400,
  "message": "No active upload session"
}
```

### Server Upload Flow

The server implements a state machine for upload handling:

1. **IDLE** → Receives `init` message → Validates parameters → Opens temp file → Returns `ready`
2. **RECEIVING** → Receives binary chunks → Writes to file → Returns `chunk_ack` after each chunk
3. **VALIDATING** → Receives `end` message → Closes file → Validates PFR1 structure → Renames file → Returns `final_response`

#### Server-Side Validation

**Init Phase:**
- Filename must end with `.pfr1`
- Orientation must be 0-3
- No other upload in progress
- Device not loading/displaying an image

**Binary Phase:**
- File size must not exceed display capacity
- Upload timeout: 60 seconds of inactivity
- Each chunk written to LittleFS temp file

**Completion Phase:**
- PFR1 magic bytes validation (`PFR1`)
- Header structure validation
- File size matches expected dimensions
- Temporary file renamed to `/image.pfr1`

#### C++ Implementation

```cpp
// ws_types.h
struct WSFinalResponse {
  constexpr static char type[] = "final_response";
  bool success;
  String message;
  String filepath;
  
  WSFinalResponse(bool s = true, const String &msg = "", const String &path = "") 
    : success(s), message(msg), filepath(path) {}

  String toJson() const;
};

// ws_server.cpp - Upload completion
if (validationResult == photo_frame::error_type::None) {
  LittleFS.remove(WS_CURRENT_IMAGE_FILENAME);
  if (LittleFS.rename(WS_UPLOAD_TEMP_FILENAME, WS_CURRENT_IMAGE_FILENAME)) {
    // Send final_response with success
    WSFinalResponse finalResponse(true, "Upload successful", WS_CURRENT_IMAGE_FILENAME);
    String json = finalResponse.toJson();
    m_webSocket->sendTXT(num, json);
    
    // Trigger display update event
    WSEvent event;
    event.type = WSEventType::IMAGE_RECEIVED;
    event.filepath = WS_CURRENT_IMAGE_FILENAME;
    event.orientation = m_uploadOrientation;
    sendEvent(event);
  } else {
    // Send final_response with failure
    WSFinalResponse finalResponse(false, "Failed to save image", "");
    m_webSocket->sendTXT(num, json);
  }
} else {
  // Validation failed
  WSFinalResponse finalResponse(false, "Invalid image file", "");
  m_webSocket->sendTXT(num, json);
}
```

### Server Configuration

**File Paths (LittleFS):**
- Temporary upload: `/upload.tmp`
- Final image: `/image.pfr1`

**Timeouts:**
- TCP handshake: 10 seconds
- Upload inactivity: 60 seconds
- Total upload: No hard limit (depends on file size and chunk rate)

**Limits:**
- Max file size: Calculated from display dimensions (e.g., 384025 bytes for 800x480 6-color)
- Chunk size: 4096 bytes (client-controlled)
- Max concurrent uploads: 1

### Error Codes

The server uses HTTP-style error codes:

- `400` - Bad Request (invalid JSON, missing fields, invalid filename, validation failed)
- `408` - Request Timeout (no chunk received within 60 seconds)
- `409` - Conflict (upload already in progress, image being loaded)
- `413` - Payload Too Large (file exceeds display size limit)
- `500` - Internal Server Error (file write failed, rename failed)
