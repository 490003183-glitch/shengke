// Run with osascript -l JavaScript. Target only the fixture's vendor editor PID.
function run(argv) {
    const system = Application('System Events');
    const proc = system.applicationProcesses.whose({unixId: Number(argv[0])})()[0];
    const window = proc.windows().find(w => w.name().endsWith('Clear'));
    const sliders = window.entireContents().filter(e => e.role() === 'AXSlider');
    if (sliders.length !== 3) throw Error('Expected the three Clear gain controls');
    for (const slider of sliders) {
        for (let i=0; i<120 && Number(slider.value())>-8; ++i)
            slider.actions.byName('AXDecrement').perform();
        console.log('Clear gain:',slider.value());
    }
}
