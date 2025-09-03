class ScreenRecorderValidator {
    constructor() {
        this.video = document.getElementById('video');
        this.canvas = document.getElementById('overlay');
        this.ctx = this.canvas.getContext('2d');
        this.videoFileInput = document.getElementById('videoFile');
        this.jsonFileInput = document.getElementById('jsonFile');
        this.playPauseBtn = document.getElementById('playPauseBtn');
        this.speedSelect = document.getElementById('speedSelect');
        this.overlayToggle = document.getElementById('overlayToggle');
        this.keyboardDisplay = document.getElementById('keyboardDisplay');
        this.errorDiv = document.getElementById('error');
        
        this.videoTimeSpan = document.getElementById('videoTime');
        this.currentFrameSpan = document.getElementById('currentFrame');
        this.eventsProcessedSpan = document.getElementById('eventsProcessed');
        this.nextEventSpan = document.getElementById('nextEvent');
        
        this.events = [];
        this.eventIndex = 0;
        this.eventsProcessed = 0;
        this.isPlaying = false;
        this.showOverlay = true;
        this.videoLoaded = false;
        this.jsonLoaded = false;
        
        this.mouseX = 0;
        this.mouseY = 0;
        this.clickRipples = [];
        
        this.currentKey = '';
        this.keyTimeout = null;
        this.lastKeyTime = 0;
        this.keyTimeoutDuration = 200;
        
        // track pending modifiers that haven't been displayed yet
        this.pendingModifiers = new Set();
        
        this.animationId = null;
        
        this.init();
    }
    
    init() {
        this.setupEventListeners();
        this.startAnimation();
    }
    
    async loadVideoFile(file) {
        try {
            const url = URL.createObjectURL(file);
            this.video.src = url;
            this.video.load();
            this.videoLoaded = true;
            this.checkBothFilesLoaded();
        } catch (error) {
            this.showError(`Failed to load video: ${error.message}`);
        }
    }
    
    async loadJsonFile(file) {
        try {
            const text = await file.text();
            const jsonData = JSON.parse(text);
            
            this.events = jsonData.events || [];
            this.eventIndex = 0;
            this.eventsProcessed = 0;
            
            if (this.events.length === 0) {
                this.showError('No events found in JSON file');
            }
            
            // sort events by timestamp just in case
            this.events.sort((a, b) => a.timestamp_ms - b.timestamp_ms);
            
            this.jsonLoaded = true;
            this.checkBothFilesLoaded();
            
            this.updateStatus();
            
        } catch (error) {
            this.showError(`Failed to load JSON: ${error.message}`);
        }
    }
    
    checkBothFilesLoaded() {
        if (this.videoLoaded && this.jsonLoaded) {
            this.clearError();
            this.validateEventTimestamps();
        }
    }
    
    setupEventListeners() {
        this.videoFileInput.addEventListener('change', (e) => {
            if (e.target.files.length > 0) {
                this.loadVideoFile(e.target.files[0]);
            }
        });
        
        this.jsonFileInput.addEventListener('change', (e) => {
            if (e.target.files.length > 0) {
                this.loadJsonFile(e.target.files[0]);
            }
        });
        
        this.playPauseBtn.addEventListener('click', () => {
            if (this.video.paused) {
                this.video.play();
            } else {
                this.video.pause();
            }
        });
        
        this.video.addEventListener('play', () => {
            this.isPlaying = true;
            this.playPauseBtn.textContent = '⏸';
        });
        
        this.video.addEventListener('pause', () => {
            this.isPlaying = false;
            this.playPauseBtn.textContent = '▶';
        });
        
        this.video.addEventListener('seeked', () => {
            this.resetEventIndex();
        });
        
        this.video.addEventListener('loadedmetadata', () => {
            this.resizeCanvas();
            this.validateEventTimestamps();
        });
        
        this.speedSelect.addEventListener('change', (e) => {
            this.video.playbackRate = parseFloat(e.target.value);
        });
        
        this.overlayToggle.addEventListener('change', (e) => {
            this.showOverlay = e.target.checked;
            this.canvas.style.display = this.showOverlay ? 'block' : 'none';
            this.keyboardDisplay.style.display = this.showOverlay ? 'block' : 'none';
        });
        
        window.addEventListener('resize', () => {
            this.resizeCanvas();
        });
    }
    
    resizeCanvas() {
        const rect = this.video.getBoundingClientRect();
        this.canvas.width = rect.width;
        this.canvas.height = rect.height;
    }
    
    validateEventTimestamps() {
        if (!this.video.duration || this.events.length === 0) return;
        
        const videoDurationMs = this.video.duration * 1000;
        const lastEvent = this.events[this.events.length - 1];
        
        // skip warning for ctrl+c edge case (recording stop command)
        const isCtrlC = lastEvent.type === 'key_down' && 
                       lastEvent.key === 'C' && 
                       lastEvent.modifiers && 
                       lastEvent.modifiers.includes('Ctrl');
        
        if (lastEvent.timestamp_ms > videoDurationMs && !isCtrlC) {
            this.showError(`Warning: Last event timestamp (${lastEvent.timestamp_ms.toFixed(2)}ms) exceeds video duration (${videoDurationMs.toFixed(2)}ms)`);
        }
    }
    
    resetEventIndex() {
        const currentTimeMs = this.video.currentTime * 1000;
        
        // clear any pending modifiers when seeking
        this.pendingModifiers.clear();
        
        // binary search for the right event index
        let left = 0;
        let right = this.events.length - 1;
        
        while (left <= right) {
            const mid = Math.floor((left + right) / 2);
            if (this.events[mid].timestamp_ms <= currentTimeMs) {
                left = mid + 1;
            } else {
                right = mid - 1;
            }
        }
        
        this.eventIndex = Math.max(0, right + 1);
        this.eventsProcessed = this.eventIndex;
    }
    
    startAnimation() {
        const animate = () => {
            if (this.showOverlay) {
                this.update();
                this.render();
            }
            this.updateStatus();
            this.animationId = requestAnimationFrame(animate);
        };
        animate();
    }
    
    update() {
        if (!this.video.duration || this.events.length === 0) return;
        
        const currentTimeMs = this.video.currentTime * 1000;
        
        // process all events up to current time
        while (this.eventIndex < this.events.length && 
               this.events[this.eventIndex].timestamp_ms <= currentTimeMs) {
            const event = this.events[this.eventIndex];
            this.processEvent(event);
            this.eventIndex++;
            this.eventsProcessed++;
        }
        
        this.clickRipples = this.clickRipples.filter(ripple => {
            ripple.age += 16;  // ~60fps
            return ripple.age < 600;
        });
        
        if (this.currentKey && Date.now() - this.lastKeyTime > this.keyTimeoutDuration) {
            this.hideKeyboardDisplay();
        }
    }
    
    processEvent(event) {
        switch (event.type) {
            case 'mouse_move':
                this.mouseX = event.x;
                this.mouseY = event.y;
                break;
                
            case 'mouse_down':
                this.addClickRipple(event.x, event.y);
                break;
                
            case 'key_down':
                this.showKey(event);
                break;
                
            case 'key_up':
                this.handleKeyUp(event);
                break;
        }
    }
    
    addClickRipple(x, y) {
        const scaleX = this.canvas.width / this.video.videoWidth;
        const scaleY = this.canvas.height / this.video.videoHeight;
        
        this.clickRipples.push({
            x: x * scaleX,
            y: y * scaleY,
            age: 0
        });
    }
    
    showKey(event) {
        const isModifierKey = this.isModifierKey(event.key);
        
        if (isModifierKey) {
            // don't display modifier keys immediately - just track them
            this.pendingModifiers.add(event.key);
            return;
        }
        
        // non-modifier key pressed - clear any pending modifiers since they're being used
        this.pendingModifiers.clear();
        
        let displayText = '';
        
        // check if we have a character but need to handle special cases
        if (event.char) {
            const charCode = event.char.charCodeAt(0);
            // check if it's a control character (ascii < 32, except tab, enter, etc.)
            if (charCode < 32 && event.char !== '\t' && event.char !== '\r' && event.char !== '\n') {
                // control character - use the key name instead
                displayText = event.key || `VK_${event.vk_code || 'Unknown'}`;
            } else if (event.char === ' ') {
                displayText = 'Space';
            } else if (event.char === '\t') {
                displayText = 'Tab';
            } else if (event.char === '\r' || event.char === '\n') {
                displayText = 'Enter';
            } else if (event.char.trim() === '') {
                // other whitespace - use key name
                displayText = event.key || `VK_${event.vk_code}`;
            } else {
                // regular printable character
                displayText = event.char.toUpperCase();
            }
        } else {
            // no character - use key name
            displayText = event.key || `VK_${event.vk_code || 'Unknown'}`;
        }
        
        // add modifiers if present
        if (event.modifiers && event.modifiers.length > 0) {
            displayText = event.modifiers.join('+') + '+' + displayText;
        }
        
        this.currentKey = displayText;
        this.lastKeyTime = Date.now();
        
        this.keyboardDisplay.textContent = displayText;
        this.keyboardDisplay.classList.add('show');
        
        if (this.keyTimeout) {
            clearTimeout(this.keyTimeout);
        }
        
        // use longer timeout for modifier combinations
        const hasModifiers = event.modifiers && event.modifiers.length > 0;
        this.keyTimeoutDuration = hasModifiers ? 800 : 400;
        
        this.keyTimeout = setTimeout(() => {
            this.hideKeyboardDisplay();
        }, this.keyTimeoutDuration);
    }
    
    handleKeyUp(event) {
        const isModifierKey = this.isModifierKey(event.key);
        
        if (isModifierKey && this.pendingModifiers.has(event.key)) {
            // modifier was released without being used in a combination
            this.pendingModifiers.delete(event.key);
            
            // show the modifier key that was pressed alone with better display (Ctrl (L) instead of LCtrl)
            const displayText = this.getModifierDisplayName(event.key);
            
            this.currentKey = displayText;
            this.lastKeyTime = Date.now();
            
            this.keyboardDisplay.textContent = displayText;
            this.keyboardDisplay.classList.add('show');
            
            if (this.keyTimeout) {
                clearTimeout(this.keyTimeout);
            }
            
            this.keyTimeoutDuration = 400;
            
            this.keyTimeout = setTimeout(() => {
                this.hideKeyboardDisplay();
            }, this.keyTimeoutDuration);
        }
    }
    
    isModifierKey(key) {
        return ['Alt', 'LAlt', 'RAlt', 'Ctrl', 'LCtrl', 'RCtrl', 'Shift', 'LShift', 'RShift', 'LWin', 'RWin'].includes(key);
    }
    
    getModifierDisplayName(key) {
        if (key.startsWith('L')) return key.substring(1) + ' (L)';
        if (key.startsWith('R')) return key.substring(1) + ' (R)';
        return key;
    }
    
    hideKeyboardDisplay() {
        this.keyboardDisplay.classList.remove('show');
        this.currentKey = '';
    }
    
    render() {
        this.ctx.clearRect(0, 0, this.canvas.width, this.canvas.height);
        
        if (!this.video.videoWidth) return;
        
        // don't render mouse cursor if no events loaded or mouse hasn't moved yet
        if (this.events.length === 0 || (this.mouseX === 0 && this.mouseY === 0)) {
            // only render click ripples if any exist
            this.renderClickRipples();
            return;
        }
        
        const scaleX = this.canvas.width / this.video.videoWidth;
        const scaleY = this.canvas.height / this.video.videoHeight;
        
        const scaledMouseX = this.mouseX * scaleX;
        const scaledMouseY = this.mouseY * scaleY;
        
        this.ctx.strokeStyle = '#4a9eff';
        this.ctx.lineWidth = 3;
        this.ctx.beginPath();
        this.ctx.arc(scaledMouseX, scaledMouseY, 20, 0, Math.PI * 2);
        this.ctx.stroke();
        
        this.renderClickRipples();
    }
    
    renderClickRipples() {
        
        if (this.clickRipples.length > 0) {
            this.clickRipples.forEach(ripple => {
                const progress = ripple.age / 600;
                const radius = 20 + (30 * progress);
                const opacity = 1 - progress;
                
                this.ctx.strokeStyle = `rgba(74, 158, 255, ${opacity})`;
                this.ctx.lineWidth = 2;
                this.ctx.beginPath();
                this.ctx.arc(ripple.x, ripple.y, radius, 0, Math.PI * 2);
                this.ctx.stroke();
            });
        }
    }
    
    updateStatus() {
        this.videoTimeSpan.textContent = this.video.currentTime.toFixed(3) + 's';
        
        const currentFrame = Math.floor(this.video.currentTime * 60);
        this.currentFrameSpan.textContent = currentFrame;
        
        this.eventsProcessedSpan.textContent = this.eventsProcessed;
        
        if (this.eventIndex < this.events.length) {
            const nextEvent = this.events[this.eventIndex];
            this.nextEventSpan.textContent = `${nextEvent.type} at ${nextEvent.timestamp_ms.toFixed(2)}ms`;
        } else {
            this.nextEventSpan.textContent = 'None';
        }
    }
    
    showError(message) {
        this.errorDiv.textContent = message;
        this.errorDiv.classList.add('show');
    }
    
    clearError() {
        this.errorDiv.classList.remove('show');
    }
}

document.addEventListener('DOMContentLoaded', () => {
    new ScreenRecorderValidator();
});
