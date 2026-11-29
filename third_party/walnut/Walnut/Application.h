#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Image.h"
#include "Layer.h"
#include "imgui.h"

struct GLFWwindow;

namespace Walnut {

struct ApplicationSpecification {
    std::string Name = "SakuraEngine - Walnut Studio Editor";
    uint32_t Width = 1920;
    uint32_t Height = 1080;
    uint32_t HeadlessFrames = 0; // 0 = interactive loop when windowing exists, >0 = deterministic N-frame run
    std::string CaptureOutputPath;
};

class Application {
public:
    explicit Application(const ApplicationSpecification& applicationSpecification = ApplicationSpecification());
    ~Application();

    static Application& Get();

    void Run();
    void StepOneFrame(float dt = 1.0f / 60.0f);
    bool SaveFramebufferPNG(const std::string& path) const;

    void SetMenubarCallback(const std::function<void()>& menubarCallback) {
        m_MenubarCallback = menubarCallback;
    }

    template <typename T>
    void PushLayer() {
        static_assert(std::is_base_of<Layer, T>::value, "Pushed type is not subclass of Layer!");
        auto layer = std::make_shared<T>();
        m_LayerStack.push_back(layer);
        layer->OnAttach();
    }

    void PushLayer(const std::shared_ptr<Layer>& layer) {
        m_LayerStack.push_back(layer);
        layer->OnAttach();
    }

    void Close();

    float GetTime() const { return m_ElapsedTime; }
    float GetFrameTime() const { return m_FrameTime; }
    uint32_t GetWidth() const { return m_Specification.Width; }
    uint32_t GetHeight() const { return m_Specification.Height; }
    const std::vector<uint8_t>& GetFramebufferRGBA() const { return m_FramebufferRGBA; }
    GLFWwindow* GetWindowHandle() const { return m_WindowHandle; }

    static void ApplySakuraWalnutDarkTheme();

private:
    void Init();
    void Shutdown();
    void RenderDrawDataSoftware(ImDrawData* drawData);

private:
    ApplicationSpecification m_Specification;
    GLFWwindow* m_WindowHandle = nullptr;
    bool m_Running = false;

    float m_TimeStep = 1.0f / 60.0f;
    float m_FrameTime = 0.01667f;
    float m_ElapsedTime = 0.0f;

    std::vector<std::shared_ptr<Layer>> m_LayerStack;
    std::function<void()> m_MenubarCallback;

    std::vector<std::unique_ptr<SoftwareTexture>> m_ManagedAtlasTextures;
    std::vector<uint8_t> m_FramebufferRGBA;
};

// Implemented by CLIENT
Application* CreateApplication(int argc, char** argv);

} // namespace Walnut
