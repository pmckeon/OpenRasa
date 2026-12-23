// SceneWidget.h - a UI SceneView widget's 3D view (the front end's FrontEnd/BkgdView: the login / character screens' backgrounds),
// drawn with RasaEdit's renderer and SceneView: its bodies (AddBody: a .geo each) at the origin, the light set the scripts give
// (SetupSceneView, gameuiutil.FrontEndLightInfo), the camera at SetCameraPos looking +z with the widget's fieldOfView, nearPlane and
// farPlane (the export's attributes; gfxView's projection FUN_005e7360: the field of view spans the view's LONGER side), cleared to
// SetClearColor.
#pragma once

#include "Renderer.h"
#include "Gpu.h"
#include "SceneSettings.h"
#include "SceneView.h"

#include <SDL3/SDL.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace scene {

// A body of the scripts (EntityBody, as snapshotted) in the scene's terms.
SceneView::ScriptBody scriptBodyOf(PreviewBody p);

class SceneWidget {
public:
    SceneWidget(gpu::Device* device, const tr::AssetLibrary& assets);
    ~SceneWidget();
    // Draws the view at width x height (its own colour target, returned) for the settings, dt seconds after the last frame.
    // UpdateCameraToHead requests are carried out here; the camera and projection they set are written back into settings.
    gpu::Texture* render(gpu::CommandBuffer* commands, SceneSettings& settings, int width, int height, float dt);
    // Whether the last render() showed the view complete: every model it asked for loaded (or failed) and the UpdateCameraToHead
    // request carried out. A buffered view's kept image waits for this (see UiRender).
    bool complete() const { return complete_; }

private:
    bool complete_ = false;
    gpu::Device* device_;
    const tr::AssetLibrary& assets_;
    std::unique_ptr<Renderer> renderer_;
    uint32_t headDone_ = 0;               // the last UpdateCameraToHead request carried out
    std::unique_ptr<tr::MapBundle> map_;
    std::unique_ptr<SceneView> view_;
    std::vector<std::string> bodies_;        // the bodies view_ was built for
};

}  // namespace scene
