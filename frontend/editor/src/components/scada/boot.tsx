import { useEffect } from "react";
import { useScada } from "@/lib/scada/store";

export function ScadaBoot() {
  const boot = useScada((s) => s.boot);
  useEffect(() => {
    boot();
  }, [boot]);
  return null;
}
