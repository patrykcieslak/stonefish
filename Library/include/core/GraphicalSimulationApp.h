/*    
    This file is a part of Stonefish.

    Stonefish is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Stonefish is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

//
//  GraphicalSimulationApp.h
//  Stonefish
//
//  Created by Patryk Cieslak on 11/28/12.
//  Copyright (c) 2012-2026 Patryk Cieslak. All rights reserved.
//

#pragma once

#include "core/SimulationApp.h"
#include <SDL2/SDL.h>
#include "graphics/OpenGLDataStructs.h"
#include "graphics/OpenGLConsole.h"
#include "graphics/IMGUI.h"
#include "graphics/OpenGLPipeline.h"

namespace sf
{
    class Entity;
    class MovingEntity;
    class OpenGLTrackball;
    
    //! A class that implements an interface of a graphical application.
    class GraphicalSimulationApp : public SimulationApp
    {
    public:
        //! A constructor.
        /*!
         \param title a title for the application
         \param dataDirPath a path to the directory containing simulation data
         \param s a structure containing the rendering settings
         \param h a structure containing the helper objects display settings
         \param sim a pointer to the simulation manager
         */
        GraphicalSimulationApp(std::string_view title, std::string_view dataDirPath, RenderSettings s, HelperSettings h, std::unique_ptr<SimulationManager> sim);

        //! A destructor.
        virtual ~GraphicalSimulationApp() = default;

        //! A method that starts the simulation on demand.
        void StartSimulation() override;

        //! A method that stops the simulation on demand.
        void StopSimulation() override;

        //! A method that resumes the simulation on demand.
        void ResumeSimulation() override;

        //! A method that performs a single simulation step and necessary updates.
        void StepSimulation() override;
        
        //! A method implementing the GUI on top of the simulation window.
        virtual void DoHUD();
        
        //! A method to enable rendering the GUI.
        void ShowHUD();
        
        //! A method to disable rendering the GUI.
        void HideHUD();
        
        //! A method to enable showing the console.
        void ShowConsole();
        
        //! A method to disable showing the console.
        void HideConsole();
        
        //! A method implementing input processing.
        virtual void ProcessInputs();
        
        //! A method implementing window event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void WindowEvent(SDL_Event* event);
        
        //! A method implementing keyboard key down event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void KeyDown(SDL_Event* event);
        
        //! A method implementing keyboard key up event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void KeyUp(SDL_Event* event);
        
        //! A method implementing mouse down event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void MouseDown(SDL_Event* event);
        
        //! A method implementing mouse up event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void MouseUp(SDL_Event* event);
        
        //! A method implementing mouse move event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void MouseMove(SDL_Event* event);
        
        //! A method implementing mouse scroll event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void MouseScroll(SDL_Event* event);
        
        //! A method implementing joystick key down event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void JoystickDown(SDL_Event* event);
        
        //! A method implementing joystick key up event handling.
        /*!
         \param event a pointer to the event info structure
         */
        virtual void JoystickUp(SDL_Event* event);

        //! A method that creates trackball view for the simulation.
        /*!
         \param center a pointer to the entity that will be the center of the trackball view
            */
        void CreateTrackball();
        
        //! A method returning a pointer to the OpenGL pipeline.
        OpenGLPipeline* GetGlPipeline();
        
        //! A method returning a pointer to the GUI.
        IMGUI* GetGui();

        //! A method returning a pointer to the trackball.
        OpenGLTrackball* GetTrackball();

        //! A method returning a pointer to the selected entity.
        std::pair<Entity*, int> GetSelectedEntity();
        
        //! A method informing if the application is graphical.
        bool HasGraphics();
        
        //! A method returning a pointer to the joystick info structure.
        SDL_Joystick* GetJoystick();
        
        //! A method returning the graphics rendering time in seconds.
        /*!
          \param max return maximum drawing time?
          \return moving average drawing time or maximum drawing time [ms]
        */
        double GetDrawingTime(bool max = false);
        
        //! A method returning the width of the window.
        int GetWindowWidth();
        
        //! A method returning the height of the window.
        int GetWindowHeight();
        
        //! A method informing if the simulation is in the loading stage.
        bool IsLoading();
        
        //! A method returning the path to the shader directory.
        std::string GetShaderPath();
        
        //! A method returning the current rendering settings.
        RenderSettings GetRenderSettings() const;
        
        //! A method returning a mutable reference to the helper object rendering settings.
        HelperSettings& GetHelperSettings();
        
    protected:
        void Init();
        void LoopInternal();
        void CleanUp();
        
        virtual void InitializeGUI();
        
    private:
        void InitializeSDL();
        void JoinSimulationThread();
        void RenderLoop();
        
        SDL_GLContext glMainContext_;
        SDL_GLContext glLoadingContext_;
        SDL_Thread* loadingThread_;
        SDL_Thread* simulationThread_;
        SDL_Window* window_;
        SDL_Event mouseWasDown_;
        SDL_Joystick* joystick_;
        std::vector<bool> joystickButtons_;
        std::vector<int16_t> joystickAxes_;
        std::vector<uint8_t> joystickHats_;
        
        std::unique_ptr<IMGUI> gui_;
        std::unique_ptr<OpenGLPipeline> glPipeline_;
        
        OpenGLTrackball* trackball_;
        MovingEntity* trackballCenter_;
        std::pair<Entity*, int> selectedEntity_;
        
        bool displayHUD_;
        bool displayKeymap_;
        bool displayConsole_;
        bool displayPerformance_;
        std::string shaderPath_;
        bool loading_;
        double drawingTime_;
        double maxDrawingTime_;
        double fps_;
        int maxCounter_;
        int windowW_;
        int windowH_;
        RenderSettings rSettings_;
        HelperSettings hSettings_;
        std::array<GLuint, 2> timeQuery_;
        GLint timeQueryPingpong_;
        
        static int RenderLoadingScreen(void* data);
        static int RunSimulation(void* data);
    };
    
    //! A structure used to pass information between threads.
    struct GraphicalSimulationThreadData
    {
        GraphicalSimulationApp& app;
    };
}
