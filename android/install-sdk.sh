#!/bin/bash
#
# install-sdk.sh - Automated Android SDK/NDK installer
#
# Downloads and installs Android SDK, NDK, and dependencies
# Requires: ~3-4 GB free disk space, Java 11+
#
# Usage: ./install-sdk.sh [--sdk-dir /path/to/sdk] [--ndk-version 25.2.9519653]

set -e

# Default values
SDK_DIR="${HOME}/Android/Sdk"
NDK_VERSION="25.2.9519653"
CMDLINE_TOOLS_VERSION="11.0"
BUILD_TOOLS_VERSION="34.0.0"
PLATFORM_API="33"
MIN_PLATFORM_API="21"

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

info() { echo -e "${GREEN}[INFO]${NC} $1"; }
warn() { echo -e "${YELLOW}[WARN]${NC} $1"; }
error() { echo -e "${RED}[ERROR]${NC} $1"; exit 1; }

# Parse arguments
while [[ $# -gt 0 ]]; do
    case $1 in
        --sdk-dir)
            SDK_DIR="$2"
            shift 2
            ;;
        --ndk-version)
            NDK_VERSION="$2"
            shift 2
            ;;
        --help)
            echo "Android SDK Installer"
            echo ""
            echo "Usage: ./install-sdk.sh [options]"
            echo ""
            echo "Options:"
            echo "  --sdk-dir PATH         SDK installation directory (default: ~/Android/Sdk)"
            echo "  --ndk-version VERSION  NDK version to install (default: 25.2.9519653)"
            echo "  --help                 Show this help message"
            exit 0
            ;;
        *)
            error "Unknown option: $1"
            ;;
    esac
done

echo "=========================================="
echo "Android SDK/NDK Installer"
echo "=========================================="
echo ""
echo "Configuration:"
echo "  SDK Directory:  $SDK_DIR"
echo "  NDK Version:    $NDK_VERSION"
echo "  Platform API:   $PLATFORM_API"
echo "  Min API:        $MIN_PLATFORM_API"
echo ""

# Check Java
if ! command -v java &> /dev/null; then
    error "Java not found. Install Java 11+ and try again."
fi

JAVA_VERSION=$(java -version 2>&1 | head -1)
info "Found: $JAVA_VERSION"

# Create SDK directory
mkdir -p "$SDK_DIR"
cd "$SDK_DIR"
info "SDK directory: $SDK_DIR"

# Download command-line tools
if [ ! -f "cmdline-tools/latest/bin/sdkmanager" ]; then
    info "Downloading command-line tools..."
    
    CMDLINE_TOOLS_URL="https://dl.google.com/android/repository/commandlinetools-linux-11.0_latest.zip"
    CMDLINE_ZIP="${HOME}/cmdline-tools.zip"
    
    if ! command -v curl &> /dev/null && ! command -v wget &> /dev/null; then
        error "curl or wget required. Install one and try again."
    fi
    
    if command -v wget &> /dev/null; then
        wget -q "$CMDLINE_TOOLS_URL" -O "$CMDLINE_ZIP" || error "Failed to download cmdline-tools"
    else
        curl -s -o "$CMDLINE_ZIP" "$CMDLINE_TOOLS_URL" || error "Failed to download cmdline-tools"
    fi
    
    unzip -q "$CMDLINE_ZIP" -d cmdline-tools/
    mv cmdline-tools/cmdline-tools/* cmdline-tools/latest/ 2>/dev/null || true
    rm "$CMDLINE_ZIP"
    info "Command-line tools installed"
fi

# Setup sdkmanager PATH
export PATH="$SDK_DIR/cmdline-tools/latest/bin:$PATH"

# Accept licenses
info "Accepting Android licenses..."
yes | sdkmanager --licenses > /dev/null 2>&1 || warn "License acceptance had issues (may be already accepted)"

# Install SDK platforms
info "Installing SDK Platform $PLATFORM_API..."
sdkmanager "platforms;android-$PLATFORM_API" > /dev/null 2>&1 || warn "Platform API $PLATFORM_API already installed"

info "Installing SDK Platform $MIN_PLATFORM_API..."
sdkmanager "platforms;android-$MIN_PLATFORM_API" > /dev/null 2>&1 || warn "Platform API $MIN_PLATFORM_API already installed"

# Install build tools
info "Installing build-tools;$BUILD_TOOLS_VERSION..."
sdkmanager "build-tools;$BUILD_TOOLS_VERSION" > /dev/null 2>&1 || warn "Build tools $BUILD_TOOLS_VERSION already installed"

# Install NDK
info "Installing NDK $NDK_VERSION..."
sdkmanager "ndk;$NDK_VERSION" > /dev/null 2>&1 || warn "NDK $NDK_VERSION already installed"

# Install CMake
info "Installing cmake;3.22.1..."
sdkmanager "cmake;3.22.1" > /dev/null 2>&1 || warn "CMake 3.22.1 already installed"

# Create local.properties
info "Creating local.properties..."
cd - > /dev/null  # Back to original directory
cat > local.properties << EOF
sdk.dir=$SDK_DIR
ndk.dir=$SDK_DIR/ndk/$NDK_VERSION
cmake.dir=$SDK_DIR/cmake/3.22.1
EOF

info "Created local.properties"

# Summary
echo ""
echo "=========================================="
echo "✓ Installation Complete!"
echo "=========================================="
echo ""
echo "Next steps:"
echo "  1. cd android"
echo "  2. ./gradlew assembleDebug"
echo "  3. ./gradlew installDebug"
echo ""
echo "Environment variables set in local.properties:"
echo "  SDK:  $SDK_DIR"
echo "  NDK:  $SDK_DIR/ndk/$NDK_VERSION"
echo ""
echo "To use in other projects, add to ~/.bashrc or ~/.zshrc:"
echo "  export ANDROID_SDK_ROOT=$SDK_DIR"
echo "  export ANDROID_NDK_ROOT=$SDK_DIR/ndk/$NDK_VERSION"
echo ""
