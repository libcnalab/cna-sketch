// SPDX-License-Identifier: MIT
#include <algorithm>
#include <clocale>
#include <cstdio>

#include "CNAUI/stage/Screen.hpp"
#include "app/MainWindow.hpp"

namespace sketch::app
{
    class App final : public application::Application
    {
    public:
        void start(stage::Stage& stage) override
        {
            window_ = std::make_unique<MainWindow>(stage);
            const auto screen = stage::Screen::getPrimary().getVisualBounds();
            auto scene = std::make_shared<scene::Scene>(window_->root(), std::clamp(screen.getWidth() * 0.8, 640.0, 1500.0), std::clamp(screen.getHeight() * 0.85, 480.0, 950.0));
            stage.setScene(scene);
            stage.setMinWidth(640);
            stage.setMinHeight(420);
            for (const double size : {32.0, 64.0, 128.0})
                if (const auto icon = programIcon(size))
                    stage.getIcons().add(icon);
            stage.setOnCloseRequest([this](stage::WindowEvent& event) {
                if (window_->mayClose())
                    window_->rememberPanels();
                else
                    event.consume();
            });
            stage.show();
            window_->installKeys(*scene);
            application::Platform::runLater([this] { window_->restorePanels(); });
            application::Platform::runLater([this, files = getParameters().getUnnamed()] {
                if (!window_->offerRecovered() && !files.empty())
                    window_->open(std::filesystem::path(files.front()));
            });
        }

    private:
        std::unique_ptr<MainWindow> window_;
    };
}

int main(int argc, char** argv)
{
    // The title of a window goes to X11 in the character set of the locale; without one, everything but ASCII is lost.
    if (std::setlocale(LC_CTYPE, "") == nullptr)
        std::setlocale(LC_CTYPE, "C.UTF-8");
    try
    {
        cnaui::application::Application::launch<sketch::app::App>(argc, argv);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "cna-sketch: %s\n", error.what());
        return 1;
    }
}
