using System.ComponentModel;
using System.Drawing.Design;
using System.Windows.Forms.Design;

namespace Homec.UIEditor;

public sealed class TexturePathEditor : UITypeEditor
{
    public override UITypeEditorEditStyle GetEditStyle(ITypeDescriptorContext? context)
    {
        return UITypeEditorEditStyle.Modal;
    }

    public override object? EditValue(ITypeDescriptorContext? context, IServiceProvider provider, object? value)
    {
        var editorService = provider.GetService(typeof(IWindowsFormsEditorService)) as IWindowsFormsEditorService;
        if (editorService == null) return value;

        using var dialog = new OpenFileDialog
        {
            Title = "Select UI Texture",
            Filter = "Image files (*.png;*.jpg;*.jpeg;*.bmp)|*.png;*.jpg;*.jpeg;*.bmp|All files (*.*)|*.*",
            InitialDirectory = TexturePathResolver.GetDefaultTextureDirectory(),
            CheckFileExists = true,
            Multiselect = false
        };

        if (value is string current && !string.IsNullOrWhiteSpace(current))
        {
            var resolved = TexturePathResolver.Resolve(current);
            if (!string.IsNullOrWhiteSpace(resolved))
            {
                dialog.FileName = resolved;
                dialog.InitialDirectory = Path.GetDirectoryName(resolved);
            }
        }

        return dialog.ShowDialog() == DialogResult.OK
            ? TexturePathResolver.ToAssetRelativePath(dialog.FileName)
            : value;
    }
}
