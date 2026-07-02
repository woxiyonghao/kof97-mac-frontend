#!/bin/bash
# macdeploy.sh
APP_PATH=$1

echo "Deploying $APP_PATH..."

# Create Frameworks directory
mkdir -p "$APP_PATH/Contents/Frameworks"

# Find the executable
EXEC_PATH="$APP_PATH/Contents/MacOS/$(basename "$APP_PATH" .app)"

# Find the SDL2 library path from otool
SDL_PATH=$(otool -L "$EXEC_PATH" | grep libSDL2 | awk '{print $1}')

if [ -n "$SDL_PATH" ]; then
    echo "Found SDL2 at $SDL_PATH"
    # Copy SDL2 library to Frameworks
    cp "$SDL_PATH" "$APP_PATH/Contents/Frameworks/"
    
    # Get just the filename
    SDL_NAME=$(basename "$SDL_PATH")
    
    # Change the rpath in the executable
    install_name_tool -change "$SDL_PATH" "@executable_path/../Frameworks/$SDL_NAME" "$EXEC_PATH"
    
    echo "Successfully bundled $SDL_NAME into the app."
else
    echo "Warning: libSDL2 not found in otool output."
fi
