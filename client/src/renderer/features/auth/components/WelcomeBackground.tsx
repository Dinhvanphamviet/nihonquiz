import { useEffect, useRef } from "react";

import { createSakuraScene } from "../lib/createSakuraScene";

export function WelcomeBackground() {
  const containerRef = useRef<HTMLDivElement>(null);

  useEffect(() => {
    const container = containerRef.current;
    if (!container) return;

    const scene = createSakuraScene(container);
    return () => {
      scene?.dispose();
    };
  }, []);

  return (
    <div
      ref={containerRef}
      aria-hidden="true"
      className="pointer-events-none absolute inset-0 z-0 overflow-hidden"
    />
  );
}
