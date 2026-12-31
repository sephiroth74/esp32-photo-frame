# ESP32 Photo Frame Mobile App - Requirements

## Overview
The ESP32 Photo Frame Mobile App is a companion application for the ESP32-based e-paper photo frame project. It allows users to process and upload images from their mobile devices to the photo frame via WiFi.

## Functional Requirements

Create small commits, try to keep under the 150 lines changes. If a task requires a bigger change, strip down the commits into smaller atomic pieces.

Never create markdown files unless specifically requested.

### FR1: Device Connection
- **FR1.1** The app shall support QR code scanning to automatically configure device connection
- **FR1.2** The app shall support manual entry of device IP address, SSID, and port
- **FR1.3** The app shall support deep linking via `photoframe://connect` scheme for instant connection
- **FR1.4** The app shall establish WebSocket connection to ESP32 device on specified port
- **FR1.5** The app shall persist the last successful connection configuration
- **FR1.6** The app shall retrieve device configuration (display type, dimensions, rotation) from ESP32
- **FR1.7** The app shall display connection status (connecting, connected, error)

### FR2: Image Selection
- **FR2.1** The app shall allow users to select images from device gallery
- **FR2.2** The app shall support common image formats (JPEG, PNG, etc.)
- **FR2.3** The app shall display selected image for preview

### FR3: Image Processing
- **FR3.1** The app shall provide crop and rotation capabilities
- **FR3.2** The app shall automatically suggest crop dimensions based on device display size
- **FR3.3** The app shall support multiple dithering algorithms:
  - Floyd-Steinberg
  - Atkinson
  - Ordered (Bayer)
  - Sierra
  - Burkes
  - Stucki
  - JarvisJudiceNinke
  - None (disable dithering)
- **FR3.4** The app shall allow adjustment of processing parameters:
  - Dithering strength (0.0 - 2.0)
  - Saturation (-1.0 - 1.0)
  - Contrast (-1.0 - 1.0)
  - Brightness (-1.0 - 1.0)
- **FR3.5** The app shall provide real-time preview of processing adjustments
- **FR3.6** The app shall support both 6-color and black/white display types
- **FR3.7** The app shall use native Rust library via FFI for high-performance image processing

### FR4: Binary Format Generation
- **FR4.1** The app shall convert processed images to .pfr1 proprietary binary format
- **FR4.2** The app shall include metadata in binary file (timestamp, orientation)
- **FR4.3** The app shall validate binary file size against device constraints
- **FR4.4** The app shall save generated .pfr1 files to device storage

### FR5: Image Upload
- **FR5.1** The app shall upload processed images to ESP32 via WebSocket
- **FR5.2** The app shall send binary data in chunks with progress tracking
- **FR5.3** The app shall display upload progress (percentage, bytes transferred)
- **FR5.4** The app shall handle upload errors and provide retry capability
- **FR5.5** The app shall receive acknowledgment from device upon successful upload
- **FR5.6** The app shall keep device awake during upload process

### FR6: User Interface
- **FR6.1** The app shall implement Material Design 3 guidelines
- **FR6.2** The app shall support light and dark themes
- **FR6.3** The app shall support Android 12+ Dynamic Color (Material You)
- **FR6.4** The app shall provide intuitive wizard-style workflow for image processing
- **FR6.5** The app shall display helpful error messages and feedback
- **FR6.6** The app shall show loading indicators during long operations

## Non-Functional Requirements

### NFR1: Performance
- **NFR1.1** Image processing shall complete within 5 seconds for typical images
- **NFR1.2** The app shall maintain responsive UI during processing operations
- **NFR1.3** Upload speed shall be limited only by WiFi connection speed
- **NFR1.4** The app shall use efficient memory management to prevent crashes on large images

### NFR2: Compatibility
- **NFR2.1** The app shall support Android 6.0+ (API level 23+)
- **NFR2.2** The app shall support iOS 12.0+
- **NFR2.3** The app shall work with ESP32 firmware versions supporting WebSocket protocol
- **NFR2.4** The app shall handle both 6-color and B/W display devices

### NFR3: Reliability
- **NFR3.1** The app shall handle network disconnections gracefully
- **NFR3.2** The app shall validate all user inputs
- **NFR3.3** The app shall prevent data loss during upload failures
- **NFR3.4** The app shall log errors for debugging purposes

### NFR4: Security
- **NFR4.1** The app shall only connect to user-specified devices
- **NFR4.2** The app shall not transmit data to external servers
- **NFR4.3** The app shall request only necessary permissions:
  - Camera (for QR scanning)
  - Storage (for image selection and saving)
  - Network (for device communication)

### NFR5: Usability
- **NFR5.1** The app shall provide clear visual feedback for all user actions
- **NFR5.2** The app shall use intuitive icons and labels
- **NFR5.3** The app shall guide users through the complete workflow
- **NFR5.4** The app shall minimize number of steps required to upload an image

### NFR6: Maintainability
- **NFR6.1** The app shall use clean architecture with separated concerns
- **NFR6.2** The app shall follow Flutter best practices
- **NFR6.3** The app shall include comprehensive logging
- **NFR6.4** The app shall use shared business logic via photoframe_common package

## Platform-Specific Requirements

### Android
- **PSR-A1** Support Android 12+ notification permissions for file sharing
- **PSR-A2** Integrate with Android system WiFi settings
- **PSR-A3** Support Material You dynamic theming

### iOS
- **PSR-I1** Support iOS photo library permissions
- **PSR-I2** Comply with App Store guidelines
- **PSR-I3** Handle background/foreground transitions gracefully

## Dependencies

### External Libraries
- **Rust photoframe_lib** - FFI library for image processing
- **Flutter SDK 3.10.7+** - Application framework
- **WebSocket** - Device communication protocol
- **QR Scanner** - Deep link QR code scanning
- **Image Picker** - Gallery access
- **FFI** - Native code integration

### Shared Components
- **photoframe_common** - Shared models and utilities between mobile/desktop apps

## Out of Scope
- Bluetooth connection support (removed from current version)
- Cloud storage integration
- Multiple device management
- Scheduled uploads
- Batch image processing
- Image editing beyond crop/rotate/dithering
- Social media integration
