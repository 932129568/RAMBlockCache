import type { ReactNode } from 'react';
import { Dialog } from 'radix-ui';
import './command-palette.css';

export default function CommandPalette({
  open, onOpenChange, restoreFocus, children,
}: {
  open: boolean;
  onOpenChange: (value: boolean) => void;
  restoreFocus: () => void;
  children: ReactNode;
}) {
  return (
    <Dialog.Root open={open} onOpenChange={onOpenChange}>
      <Dialog.Portal>
        <Dialog.Overlay className="rbc-command-overlay rbc-overlay" />
        <Dialog.Content
          className="rbc-command-panel rbc-pop-in"
          aria-describedby={undefined}
          onCloseAutoFocus={(event) => {
            event.preventDefault();
            restoreFocus();
          }}
        >
          <div className="flex items-center justify-between gap-2">
            <Dialog.Title className="text-sm font-semibold">快捷命令面板</Dialog.Title>
            <Dialog.Close type="button" className="rbc-btn rbc-btn-ghost">关闭</Dialog.Close>
          </div>
          {children}
        </Dialog.Content>
      </Dialog.Portal>
    </Dialog.Root>
  );
}
