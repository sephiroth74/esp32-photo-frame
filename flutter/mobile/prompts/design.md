# ESP32 Photo Frame Mobile App - Visual Design & Navigation

## Design Goals
- Minimalist, calm, and fast to scan.
- Clear hierarchy with few visual accents.
- Material Design principles with system-driven colors.
- Platform-appropriate typography and spacing.

## Material & Platform Principles
- Use Material Design structure and component behavior.
- Follow system palettes (dynamic color on Android, system colors on iOS).
- Use platform font from Material theme:
  - Android: system Material font (Roboto or system default)
  - iOS: system font via Cupertino (San Francisco)
- Avoid custom fonts and heavy decoration.

## Navigation Structure

### Primary Flow
```
Home
  ├─ Scan QR Code → QR Scanner
  ├─ Enter Manually → Configuration
  └─ Deep Link → Configuration
Configuration
  ↓
Image Select
  ↓
Processing Wizard
  ├─ Crop & Rotate
  ├─ Dithering
  └─ Review
Upload
  ↓
Success / Error
```

### Navigation Patterns
- Stack-based navigation with explicit Back/Next actions.
- Wizard uses a persistent step title and progress context.
- Success/Error screens provide clear exit actions.

## Visual System

### Color & Theme
- Use dynamic system palettes for primary, secondary, and surface colors.
- No custom brand palette; colors must come from system theme.
- Emphasis is created with elevation, spacing, and typography, not color.
- State colors follow Material semantic roles (success, warning, error).

### Typography
- Use Material theme typography with platform defaults.
- Large titles for screen headers, regular body for instructions.
- Avoid excessive weight changes; use one bold style for primary CTA context.

### Layout Principles
- Single-column layouts.
- Edge-to-edge content with consistent padding (16-24px).
- Full-width buttons and cards for primary actions.
- Minimal borders, rely on spacing and elevation.

### Iconography
- Use Material icons for consistency.
- Icons only where they improve scanning, not decorative.

## Screen Layouts & Wireframes

### Home
- Title and short subtitle at top.
- Two primary action cards: Scan QR Code, Enter Manually.

Wireframe:
```
┌────────────────────────────┐
│  ESP32 Photo Frame          │
│  Upload an image             │
│                              │
│  [App Icon]                  │
│                              │
│  ┌────────────────────────┐ │
│  │ Scan QR Code           │ │
│  │ Use the frame QR code  │ │
│  └────────────────────────┘ │
│                              │
│  ┌────────────────────────┐ │
│  │ Enter Manually         │ │
│  │ Type IP, SSID, Port    │ │
│  └────────────────────────┘ │
└────────────────────────────┘
```

### QR Scanner
- Full-screen camera view.
- Simple scan frame and a close action.

Wireframe:
```
┌────────────────────────────┐
│  ← Scan QR Code             │
│────────────────────────────│
│  [Camera Preview]           │
│     ┌──────────────┐        │
│     │   Scan Box   │        │
│     └──────────────┘        │
│                              │
│  Align QR code within frame  │
└────────────────────────────┘
```

### Configuration
- Minimal form with 3 fields and a primary CTA.
- Secondary action to open WiFi settings.

Wireframe:
```
┌────────────────────────────┐
│  ← Configuration            │
│────────────────────────────│
│  IP Address                 │
│  [____________________]     │
│  SSID                       │
│  [____________________]     │
│  Port                       │
│  [________]                 │
│                              │
│  [ Connect ]                 │
│  [ Open WiFi Settings ]      │
└────────────────────────────┘
```

### Image Select
- Grid of thumbnails.
- Selected image indicated with subtle highlight.

Wireframe:
```
┌────────────────────────────┐
│  ← Select Image             │
│────────────────────────────│
│  [□][□][□]                  │
│  [□][■][□]  (■ selected)    │
│  [□][□][□]                  │
│                              │
│  [ Continue ]                │
└────────────────────────────┘
```

### Crop & Rotate (Wizard Step 1)
- Large preview with crop overlay.
- Rotation controls below.

Wireframe:
```
┌────────────────────────────┐
│  ← Crop & Rotate (1/3)      │
│────────────────────────────│
│  [ Image Preview ]          │
│  [ Crop Overlay ]           │
│                              │
│  [⟲]  Rotate 90°  [⟳]       │
│                              │
│  [ Back ]       [ Next ]     │
└────────────────────────────┘
```

### Dithering (Wizard Step 2)
- Preview area with simple toggle or split.
- Compact control panel for method and sliders.

Wireframe:
```
┌────────────────────────────┐
│  ← Dithering (2/3)          │
│────────────────────────────│
│  [ Preview Before/After ]   │
│                              │
│  Method: [Floyd ▼]           │
│  Strength: [────●──]         │
│  Saturation: [──●────]       │
│  Contrast: [───●───]         │
│  Brightness: [──●────]       │
│                              │
│  [ Back ]       [ Next ]     │
└────────────────────────────┘
```

### Review (Wizard Step 3)
- Final preview with a short settings summary.
- Primary CTA for upload.

Wireframe:
```
┌────────────────────────────┐
│  ← Review (3/3)             │
│────────────────────────────│
│  [ Final Preview ]          │
│                              │
│  Method: Floyd               │
│  Strength: 0.8               │
│  Rotation: 90°               │
│                              │
│  [ Generate & Upload ]       │
│  [ Back ]                    │
└────────────────────────────┘
```

### Upload
- Centered progress with clear percentage and status.

Wireframe:
```
┌────────────────────────────┐
│  Uploading                  │
│────────────────────────────│
│  [■■■■■■■■□□] 72%            │
│  1.2 MB / 1.7 MB             │
│  Do not close the app        │
│                              │
│  [ Cancel ]                  │
└────────────────────────────┘
```

### Success
- Calm confirmation with a single primary action.

Wireframe:
```
┌────────────────────────────┐
│  Success                    │
│────────────────────────────│
│  ✓ Image uploaded           │
│                              │
│  [ Back to Home ]            │
└────────────────────────────┘
```

### Error
- Minimal error with retry and home actions.

Wireframe:
```
┌────────────────────────────┐
│  Upload Failed              │
│────────────────────────────│
│  ! Connection lost           │
│                              │
│  [ Retry ]                   │
│  [ Back to Home ]            │
└────────────────────────────┘
```

## States & Feedback
- Loading overlay for long steps.
- Snackbars for minor feedback.
- Disabled CTAs until inputs are valid.

## Accessibility
- Minimum tap target 44x44px.
- Text scales without breaking layout.
- High contrast from system theme.

## Motion & Transitions
- Subtle default Material transitions.
- No decorative animations; only functional feedback.
